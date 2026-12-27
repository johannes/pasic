' Loaded by interop.bas: declarations and procedures only.
DEFINT A-Z
CONST LIBVERSION$ = "1.0"
FUNCTION Twice (n)
    Twice = n * 2
END FUNCTION
SUB Shout (s$)
    PRINT \STRTOUPPER$(s$); "!"
END SUB
