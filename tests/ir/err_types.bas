' OPTION TYPES QB: constants that do not fit their type
OPTION TYPES QB
a% = 32768
b& = 2147483648
c! = 1D+39
d% = 1% * 40000
PRINT CINT(40000), CLNG(3E+9)
x% = 32767 + 1
y% = &HFFFF
