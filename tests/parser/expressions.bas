' Precedence follows QuickBASIC (DESIGN.md 5.1)
X = -2 ^ 2
X = 2 ^ 3 ^ 2
X = 2 ^ -1
X = A + B * C - D / E
X = A \ B MOD C
X = A MOD B + C
X = A = B
X = 1 < 2 = -1
X = NOT A = B AND C OR D XOR E EQV F IMP G
X = NOT NOT A
X = -A * B
X = (A + B) * C
X = A(1, 2) + F#() + LEFT$(S$, 3)
S$ = "a" + B$ + "c"
X = &H1F + &O17 + 1.5E3 + 10#
' \ is integer division in operator position, PHP name in operand position
X% = A \ B
X% = \STRLEN%(B$) \ 2
X% = A \STRLEN%(B$)
R# = \SQRT#(144)
R = \Foo\bar%(1)
CONST M = \PHP_INT_MAX
