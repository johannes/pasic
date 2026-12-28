# How it works

PASIC has no interpreter of its own. It is a compiler that produces the data structure PHP's own compiler produces, a `zend_op_array` of Zend opcodes, and hands it to PHP. From then on the Zend VM runs BASIC code exactly as it runs PHP code. This page shows the two pieces that make that possible, first in the original PASIC of 2009 and then in a minimal version for PHP 8.4, and then what the real compiler adds.

## The idea: replace `zend_compile_file`

Whenever PHP needs to run a file, for `php file.php` as well as for `include` and `require`, it calls the function pointer `zend_compile_file`. The pointer exists so that extensions can replace it, and opcache does just that to return cached op arrays. An extension that replaces it with its own function sees every file before PHP does. It can compile the files it recognises itself and pass the others to the function it replaced.

Without that hook, PHP happily "runs" a BASIC program: a file without `<?php` is inline HTML, so PHP prints the source.

```
$ php hello.bas
10 PRINT "Hello"
```

## PASIC 2009

The first PASIC was written in December 2009 for PHP 5.3 and is kept on the [`archive` branch](https://github.com/johannes/pasic/tree/archive). It is one C file of about 250 lines, understands `PRINT`, `GOTO`, `END` and `REM`, and passed its four tests, for example:

```basic
10 PRINT "YES"
20 END
30 PRINT "NO"
```

It installs its hook when the module starts, keeping the old function for every other file:

```c
static zend_op_array *(*orig_compile_file)(zend_file_handle *file_handle, int type TSRMLS_DC);

PHP_MINIT_FUNCTION(pasic)
{
	orig_compile_file = zend_compile_file;
	zend_compile_file = pasic_compile_file;

	return SUCCESS;
}
```

The hook looks at the file name, and for `.bas` files creates an op array and compiles the program line by line:

```c
static zend_op_array *pasic_compile_file(zend_file_handle *file_handle, int type TSRMLS_DC)
{
	...
	if (filename_len > 4 && memcmp(&file_handle->filename[filename_len-4], ".bas", 4) != 0) {
		return orig_compile_file(file_handle, type TSRMLS_CC);
	}

	op = emalloc(sizeof(zend_op_array));
	pasic_init_op_array(op);
	...
	while (!php_stream_eof(stream)) {
		char line[1024];
		if (php_stream_gets(stream, line, sizeof(line))) {
			if (pasic_compile_line(op, line) == FAILURE) { ... return NULL; }
		}
		...
	}
	...
	fix_jmps(op);
	pass_two(op TSRMLS_CC);
	return op;
}
```

Each BASIC line becomes one opcode. The "parser" is `strtok`. `PRINT` is PHP's `echo`:

```c
	opline = get_next_op(op TSRMLS_CC);
	opline->lineno = lineno;
	...
	if (memcmp(token, "PRINT", sizeof("PRINT")) == 0) {
		token = strtok(NULL, "\"");
		...
		opline->opcode = ZEND_ECHO;
		opline->op1.op_type = IS_CONST;
		ZVAL_STRING(&opline->op1.u.constant, token, 1);
		SET_UNUSED(opline->op2);
	} else if (memcmp(token, "GOTO", sizeof("GOTO")) == 0) {
		...
		opline->opcode = ZEND_JMP;
		opline->extended_value = target;   /* a BASIC line number, for now */
	} else if (memcmp(token, "END", sizeof("END")) == 0) {
		opline->opcode = ZEND_RETURN;
		...
	}
```

A `GOTO` can jump forward, to a line that is not compiled yet, so the target is parked in `extended_value` as a BASIC line number. When the whole file is compiled, `fix_jmps` replaces it with the index of the first opcode at or after that line, and `pass_two()` turns indexes into the form the VM uses. That is all a compiler for the Zend VM needs: opcodes with operands, constants, jump targets, and `pass_two()`.

The 2009 version had its charms. For example, its file-name test hands a file back to PHP only if the name is longer than four characters, so a PHP script named `test` is compiled as BASIC.

## The same on PHP 8.4

The idea has not changed, but almost every detail of the op array has. Here is a complete extension for PHP 8.4 that compiles one fixed program for any `.bas` file. It leaves out the parser so the opcodes stand out:

```basic
10 PRINT "Hello"
20 GOTO 40
30 PRINT "skipped"
40 END
```

```c
#include "php.h"
#include "zend_compile.h"

static zend_op_array *(*orig_compile_file)(zend_file_handle *file_handle, int type);

/* Appends an opcode; operands start out IS_UNUSED. */
static zend_op *emit(zend_op_array *op_array, uint8_t opcode, uint32_t lineno)
{
	op_array->opcodes = erealloc(op_array->opcodes, (op_array->last + 1) * sizeof(zend_op));
	zend_op *opline = &op_array->opcodes[op_array->last++];
	memset(opline, 0, sizeof(*opline));
	opline->opcode = opcode;
	opline->lineno = lineno;
	return opline;
}

/* Adds a literal and returns its index (operands refer to literals by index
 * until pass_two). */
static uint32_t literal(zend_op_array *op_array, zval *zv)
{
	op_array->literals = erealloc(op_array->literals, (op_array->last_literal + 1) * sizeof(zval));
	ZVAL_COPY_VALUE(&op_array->literals[op_array->last_literal], zv);
	return op_array->last_literal++;
}

static zend_op_array *tiny_compile_file(zend_file_handle *file_handle, int type)
{
	char *buf;
	size_t len;

	zend_string *name = file_handle->filename;
	if (!name || ZSTR_LEN(name) < 4 || strcasecmp(ZSTR_VAL(name) + ZSTR_LEN(name) - 4, ".bas") != 0) {
		return orig_compile_file(file_handle, type);
	}
	if (zend_stream_fixup(file_handle, &buf, &len) == FAILURE) {
		return NULL;
	}
	zend_llist_add_element(&CG(open_files), file_handle);
	file_handle->in_list = 1;

	/* init_op_array takes the op array's file name from here. */
	zend_string *saved_filename = CG(compiled_filename);
	zend_set_compiled_filename(file_handle->opened_path ? file_handle->opened_path : name);
	zend_op_array *op_array = emalloc(sizeof(zend_op_array));
	init_op_array(op_array, ZEND_USER_FUNCTION, 0);
	/* A file's op array gets its runtime cache from the heap when it runs
	 * (as zend_compile() arranges for PHP files). */
	op_array->fn_flags |= ZEND_ACC_HEAP_RT_CACHE;
	op_array->line_start = 10;
	op_array->line_end = 40;

	/* 10 PRINT "Hello" */
	zval zv;
	ZVAL_STR(&zv, zend_string_init("Hello\n", 6, 0));
	zend_op *opline = emit(op_array, ZEND_ECHO, 10);
	opline->op1_type = IS_CONST;
	opline->op1.constant = literal(op_array, &zv);

	/* 20 GOTO 40 */
	opline = emit(op_array, ZEND_JMP, 20);
	opline->op1.opline_num = 3;	/* absolute until pass_two */

	/* 30 PRINT "skipped" */
	ZVAL_STR(&zv, zend_string_init("skipped\n", 8, 0));
	opline = emit(op_array, ZEND_ECHO, 30);
	opline->op1_type = IS_CONST;
	opline->op1.constant = literal(op_array, &zv);

	/* 40 END */
	ZVAL_LONG(&zv, 1);
	opline = emit(op_array, ZEND_RETURN, 40);
	opline->op1_type = IS_CONST;
	opline->op1.constant = literal(op_array, &zv);

	/* pass_two shrinks the arrays to the sizes in CG(context). */
	zend_oparray_context saved = CG(context);
	memset(&CG(context), 0, sizeof(CG(context)));
	CG(context).opcodes_size = op_array->last;
	CG(context).literals_size = op_array->last_literal;
	pass_two(op_array);
	CG(context) = saved;
	zend_restore_compiled_filename(saved_filename);
	return op_array;
}

PHP_MINIT_FUNCTION(tiny)
{
	orig_compile_file = zend_compile_file;
	zend_compile_file = tiny_compile_file;
	return SUCCESS;
}

zend_module_entry tiny_module_entry = {
	STANDARD_MODULE_HEADER, "tiny", NULL, PHP_MINIT(tiny), NULL, NULL, NULL, NULL, "0.1", STANDARD_MODULE_PROPERTIES
};
ZEND_GET_MODULE(tiny)
```

Built with a one-line `config.m4` (`PHP_NEW_EXTENSION(tiny, tiny.c, $ext_shared)`) and `phpize && ./configure && make`, it runs BASIC files directly and from PHP:

```
$ php -d extension=./modules/tiny.so hello.bas
Hello
$ php -d extension=./modules/tiny.so -r 'include "hello.bas"; echo "back in PHP\n";'
Hello
back in PHP
```

and opcache's debug output shows the op array exactly as if PHP had compiled it:

```
$_main:
     ; (lines=4, args=0, vars=0, tmps=0)
     ; (before optimizer)
     ; hello.bas:10-40
0000 ECHO string("Hello
")
0001 JMP 0003
0002 ECHO string("skipped
")
0003 RETURN int(1)
```

### What changed since PHP 5

- **Operands.** In PHP 5 an operand held its constant `zval` inline (`op1.u.constant`). Today constants live in the op array's literal table, and an operand refers to one by index (`op1.constant`) until `pass_two()` turns the index into an offset from the opline. The operand type moved out of the operand into `op1_type`, `op2_type` and `result_type`.
- **Jumps.** Before `pass_two()`, a jump target is the absolute index of the target opline (`op1.opline_num`). `pass_two()` makes it relative to the jumping opline, so an op array can be moved in memory, which opcache does when it copies it into shared memory.
- **`pass_two()` does more.** It also turns temporary-variable numbers into offsets in the call frame, installs the VM handler for each opcode (the handler depends on the operand types: `ECHO` with a `CONST` operand is a different C function from `ECHO` with a `CV`), and computes the live ranges of temporaries, for cleaning up when an exception unwinds. It sizes its final reallocations from `CG(context)`, which belongs to whatever PHP compilation is in progress. A compiler that runs outside PHP's own compiler, here for an `include` in the middle of a running script, has to set it up and restore it.
- **The file handle.** The hook gets the file's contents with `zend_stream_fixup()` and adds the handle to `CG(open_files)`, as PHP's own `compile_file()` does, so that PHP closes and frees it at the end of the request.
- **No more `TSRMLS_DC`.** Thread safety no longer needs an extra parameter on every function.

### Where opcache comes in

Extensions start before zend_extensions. So when opcache starts, PASIC's hook is already in `zend_compile_file`. Opcache saves it as "the original compiler" and installs its own hook in front. For a `.bas` file, opcache looks in its cache first and calls PASIC only on a miss. It then runs its optimizer over the op array, copies it into shared memory, and from then on serves it to every request without compiling. With the JIT enabled, it compiles the opcodes to machine code. None of this needs any PASIC code: an op array is an op array.

(That is also why `opcache.file_update_protection` matters for experiments: opcache does not cache a file changed in the last two seconds, and then its debug output stays silent.)

## What PASIC does today

The hook in [`src/zend/php_pasic.cpp`](https://github.com/johannes/pasic/blob/master/src/zend/php_pasic.cpp) is still the 2009 one in spirit: check the name, read the file, compile, return an op array. Between reading and returning there is now a real compiler ([DESIGN.md](https://github.com/johannes/pasic/blob/master/DESIGN.md), sections 3 and 19):

1. a **lexer** and **parser** for QuickBASIC's grammar, producing an AST;
2. **semantic checks and lowering** to a typed, backend-independent **IR** (an interpreter for this IR, `pasic --run`, tests the front end without PHP);
3. the **Zend backend** ([`src/zend/zend_backend.cpp`](https://github.com/johannes/pasic/blob/master/src/zend/zend_backend.cpp)), which emits opcodes the way the example above does, with `new_op`, `add_literal` and operand helpers, fixes up jumps to labels, and calls `pass_two()`.

The 2009 test program, given the `GOTO` that the tests did not have:

```basic
10 PRINT "YES"
20 GOTO 40
30 PRINT "NO"
40 END
```

compiles to this (`opcache.opt_debug_level=0x10000`):

```
0000 INIT_FCALL 2 112 string("pasic\\runtime\\program_init")
0001 SEND_VAL string("") 1
0002 SEND_VAL string("") 2
0003 DO_ICALL
0004 INIT_FCALL 2 112 string("pasic\\runtime\\print_string")
0005 SEND_VAL int(0) 1
0006 SEND_VAL string("YES") 2
0007 DO_ICALL
0008 INIT_FCALL 1 96 string("pasic\\runtime\\print_newline")
0009 SEND_VAL int(0) 1
0010 DO_ICALL
0011 JMP 0019
0012 INIT_FCALL 2 112 string("pasic\\runtime\\print_string")
0013 SEND_VAL int(0) 1
0014 SEND_VAL string("NO") 2
0015 DO_ICALL
0016 INIT_FCALL 1 96 string("pasic\\runtime\\print_newline")
0017 SEND_VAL int(0) 1
0018 DO_ICALL
0019 RETURN int(1)
0020 RETURN int(1)
```

and, after opcache's optimizer (`0x20000`), to this:

```
0000 INIT_FCALL 2 112 string("pasic\\runtime\\program_init")
0001 SEND_VAL string("") 1
0002 SEND_VAL string("") 2
0003 DO_ICALL
0004 INIT_FCALL 2 112 string("pasic\\runtime\\print_string")
0005 SEND_VAL int(0) 1
0006 SEND_VAL string("YES") 2
0007 DO_ICALL
0008 INIT_FCALL 1 96 string("pasic\\runtime\\print_newline")
0009 SEND_VAL int(0) 1
0010 DO_ICALL
0011 RETURN int(1)
```

The optimizer saw that line 30 can never run, removed it, and replaced the jump to a `RETURN` with the `RETURN` itself.

Some things are different from 2009:

- **`PRINT` is not `ECHO`.** BASIC's `PRINT` has print zones, a cursor column that `TAB` and `,` depend on, and, in console programs, a screen to write into instead of standard output. So it calls PASIC's runtime library, a set of internal PHP functions in the extension (`pasic\runtime\…`), with `INIT_FCALL`/`DO_ICALL`, the opcodes PHP uses to call `strlen()`. Where PHP's own opcodes have the right meaning, PASIC uses them directly: arithmetic and comparisons, jumps, `FOR` loops, array access, records (`FETCH_OBJ_R`), PHP function and method calls.
- **Variables are compiled variables (CVs)**, the slots PHP uses for local `$variables`, with their BASIC names such as `$ROW%`. Module-level variables are PHP globals, bound with `BIND_GLOBAL`.
- **`SUB`s and `FUNCTION`s are PHP functions.** Each gets an op array of its own, built the same way and added to `CG(function_table)` under the name `pasic\<name>`, so PHP code can call them ([Calling PASIC from PHP](extensions/calling-from-php.md)) and Reflection can describe them.
- **`GOSUB` has no PHP equivalent**, so it pushes a return-site number onto a hidden array, and `RETURN` pops it and jumps through `SWITCH_LONG`, PHP's jump table for `switch`.
- **Compile errors** are thrown as PHP `ParseError`s with the BASIC file and line, as PHP reports its own syntax errors.

The [NIBBLES page](examples/nibbles.md) walks through the opcodes of a larger program: a `FUNCTION` with record and array access, console output, `GOSUB`, `PEEK` and `POKE`.

## Looking at the opcodes yourself

Opcache prints op arrays when `opcache.opt_debug_level` is set: `0x10000` before its optimizer, `0x20000` after.

```sh
php -d extension=pasic.so -d opcache.enable_cli=1 -d opcache.file_update_protection=0 \
    -d opcache.opt_debug_level=0x10000 program.bas
```

In the dev container use `./pasic-run` with the same `-d` options; it loads the extension itself.
