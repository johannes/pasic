# How it works

The Zend VM, the engine that runs PHP, knows little about the PHP language. It executes op arrays: lists of opcodes such as `ECHO`, `ADD`, `JMP` or `RETURN`, whose operands are constants, variables and temporary values held in `zval`s. PHP's compiler is one way to produce op arrays. An extension can produce them from source code in another language. The VM then runs them like compiled PHP, and opcache, its optimizer and the JIT treat them like compiled PHP too.

This page shows the fundamentals of that, using the first version of PASIC, written in 2009 for PHP 5.3, which compiles a three-statement BASIC, and the same code for PHP 8.4. It explains the parts of the Zend engine involved and what an extension has to take care of so that the engine accepts the result. Little of it is specific to BASIC.

## Taking over a file: `zend_compile_file`

Whenever PHP needs to run a file, for `php file.php` as well as for `include` and `require`, it calls the function pointer `zend_compile_file`, which returns the file's op array. An extension can replace the pointer with a function of its own. That function then sees every file first: it compiles the files it recognises and passes the others to the function it replaced.

Without such a hook PHP treats a file without `<?php` as inline HTML, so it prints a BASIC program instead of running it:

```
$ php hello.bas
10 PRINT "Hello"
```

## The 2009 version

The first PASIC is kept on the [`archive` branch](https://github.com/johannes/pasic/tree/archive): one C file of about 250 lines for PHP 5.3 that understands `PRINT`, `GOTO`, `END` and `REM`. A test program:

```basic
10 PRINT "YES"
20 END
30 PRINT "NO"
```

The extension installs its hook when the module starts and keeps the previous function:

```c
static zend_op_array *(*orig_compile_file)(zend_file_handle *file_handle, int type TSRMLS_DC);

PHP_MINIT_FUNCTION(pasic)
{
	orig_compile_file = zend_compile_file;
	zend_compile_file = pasic_compile_file;

	return SUCCESS;
}
```

The hook passes files without the `.bas` extension on, creates an op array for the others, and compiles the program line by line:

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
	opline = get_next_op(op TSRMLS_CC);
	opline->opcode = ZEND_RETURN;
	...
	fix_jmps(op);
	pass_two(op TSRMLS_CC);
	return op;
}
```

Each BASIC line becomes one opcode, appended with the engine's `get_next_op()`. `PRINT` becomes `ECHO` with a constant operand, `GOTO` becomes `JMP`, and `END` becomes `RETURN`:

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

Three things in this code are needed by any compiler for the VM:

- **Jumps are resolved after the whole file is compiled.** A `GOTO` can jump forward, to a line that has no opcode yet. The target is parked in `extended_value` as a BASIC line number, and `fix_jmps` replaces it at the end with the index of the first opcode at or after that line.
- **The op array ends with `RETURN`**, also when the program does not say `END`. PHP's compiler always adds one, and the VM relies on it: it does not check whether it ran past the last opcode.
- **`pass_two()` finishes the op array.** The engine's own compiler calls it at the end of every op array. It converts operands and jump targets from the form that is convenient while compiling into the form the VM executes.

## The same for PHP 8.4

The approach is unchanged, but the op array's details have changed since PHP 5. This is a complete extension for PHP 8.4 that compiles one fixed program for any `.bas` file. A parser, like the 2009 one, would produce the same calls from the source.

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

With a `config.m4` containing `PHP_NEW_EXTENSION(tiny, tiny.c, $ext_shared)`, it builds with `phpize && ./configure && make`. The file then runs on its own and from PHP code:

```
$ php -d extension=./modules/tiny.so hello.bas
Hello
$ php -d extension=./modules/tiny.so -r 'include "hello.bas"; echo "back in PHP\n";'
Hello
back in PHP
```

Opcache's debug output (see [below](#looking-at-op-arrays)) shows the op array as the VM sees it:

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

## What the engine expects

These are the points in the code above where the Zend engine has expectations. Most of them come from what PHP's own `compile_file()` and `zend_compile()` do, and a replacement has to do the same.

### The hook

- **Pass on what you do not compile.** Other extensions may have hooked `zend_compile_file` before yours, and PHP files must still reach PHP's compiler. Call the saved function for every file that is not yours.
- **Opcache wraps your hook.** Extensions start before zend_extensions. When opcache starts, your function is already in `zend_compile_file`, so opcache saves it as the compiler it calls on a cache miss and installs its own function in front. For your files this means that opcache caches the op arrays you return, runs its optimizer over them, copies them into shared memory, and, with the JIT on, compiles them to machine code. Your hook runs only when a file is not in the cache.
- **Read the file through the file handle.** `zend_stream_fixup()` gives the contents of whatever the handle refers to: a path, an open stream, or a stream wrapper such as `phar://`. Then add the handle to `CG(open_files)` and set `in_list`, as `compile_file()` does, so that PHP closes and frees it at the end of the request.
- **Report failures as PHP does.** Returning `NULL` means compilation failed, and the hook reports why. For a syntax error, throw a `ParseError` with the file and line, so that the error looks like PHP's own. For a file that cannot be read, `compile_file()` adds the handle to `CG(open_files)` anyway (so it is freed) and reports the failed `include` or `require` with `zend_message_dispatcher()`. The example above leaves both out.

### The op array

- **Set the compiled file name first.** `init_op_array()` copies the file name from `CG(compiled_filename)`. Without it the op array has no file name, and in PHP 8.4 `init_op_array()` crashes. Set it with `zend_set_compiled_filename()` and restore the previous one, because the hook can run in the middle of another file's execution, from an `include`.
- **A file's op array takes its runtime cache from the heap.** PHP marks the op array of a file with `ZEND_ACC_HEAP_RT_CACHE`. Without the flag the runtime cache the VM allocates for an included file is not freed.
- **Allocate with the engine's allocators.** PHP destroys the op array with `destroy_op_array()` after running it, or opcache does after copying it. So the op array, its opcodes and literals, and the strings in them must come from `emalloc` and `zend_string`, as the engine would allocate them.
- **Line numbers matter.** Each opline's `lineno` is what error messages, stack traces and debuggers show. `line_start` and `line_end` describe the whole op array.

### Opcodes and operands

- **Every operand has a type.** `op1_type`, `op2_type` and `result_type` are `IS_UNUSED`, `IS_CONST` (a literal), `IS_CV` (a named variable, `$x` in PHP), `IS_TMP_VAR` or `IS_VAR` (intermediate results). Clearing the opline to zero makes all of them `IS_UNUSED`. Since PHP 7 the type is a separate field; in PHP 5 it was part of the operand.
- **Constants live in the literal table.** In PHP 5 a constant operand held its `zval` in the opline. Now the op array has a table of literals, and before `pass_two()` an operand refers to one by its index.
- **Jump targets are absolute until `pass_two()`.** While compiling, a jump names the index of the target opline (`op1.opline_num` for `JMP`; conditional jumps use `op2`). Resolve forward jumps once all oplines exist, as the 2009 `fix_jmps` did.
- **Each opcode has its own operand conventions.** Which operands an opcode reads, which operand types it accepts, and what `extended_value` means differ from opcode to opcode. The reference is `Zend/zend_vm_def.h`, where each handler is declared with the operand types it supports, and `Zend/zend_compile.c`, which shows how PHP's compiler emits each opcode.
- **End with `RETURN`.** The VM does not stop at the end of the array.

### `pass_two()`

`pass_two()` turns literal indexes into offsets from the opline, makes jump targets relative so that the op array can be moved in memory (opcache moves it into shared memory), turns temporary-variable numbers into offsets in the call frame, computes live ranges for temporaries, and installs a VM handler for each opline. The handler depends on the operand types: `ECHO` with an `IS_CONST` operand is a different C function from `ECHO` with an `IS_CV` operand. That is why the types must be right before `pass_two()` runs.

`pass_two()` also shrinks the opcode and literal arrays to the sizes recorded in `CG(context)`. That context belongs to PHP's compiler, and while a script runs it can hold the state of another compilation. Save it, fill in your own sizes, and restore it afterwards.

### Opcache and the JIT

Opcache's optimizer and the JIT analyse the op array: they follow jumps, infer types, and remove code that cannot run. They assume that the op array looks like something PHP's compiler could have produced. An opline with an operand type its handler does not support, or a temporary that is used on one path without being set, can work in the plain VM and fail once opcache is on. Test with `opcache.enable_cli=1`, and with the JIT, from the start.

### PHP versions

The layout of `zend_op` and `zend_op_array`, the opcodes and their operand conventions, and helpers such as `pass_two()` are internal to the engine and change between PHP versions. The 2009 code does not compile against current PHP versions, and the PHP 8.4 code above may need changes for later versions. Keep the code that builds op arrays in one place, and check it against `zend_compile.c` of each PHP version you support.

## Looking at op arrays

Opcache prints the op arrays it compiles when `opcache.opt_debug_level` is set: `0x10000` before its optimizer, `0x20000` after.

```sh
php -d opcache.enable_cli=1 -d opcache.file_update_protection=0 \
    -d opcache.opt_debug_level=0x10000 -d extension=./modules/tiny.so hello.bas
```

Opcache does not cache files changed in the last two seconds, and then prints nothing; `opcache.file_update_protection=0` turns that off.

## From here to PASIC

Today's PASIC uses the same hook and builds op arrays the same way, in [`src/zend/zend_backend.cpp`](https://github.com/johannes/pasic/blob/master/src/zend/zend_backend.cpp). In between, it has a parser for QuickBASIC and an intermediate representation. Its op arrays also use variables, function calls and functions of their own. The [NIBBLES page](examples/nibbles.md) shows the opcodes it generates for a larger program.
