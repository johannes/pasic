' Records for tests/zend/record_classes.php
TYPE DateRec
    day AS INTEGER
    month AS INTEGER
    year AS LONG
END TYPE

TYPE Account
    owner AS STRING * 8
    balance AS DOUBLE
    opened AS DateRec
END TYPE

' Called from PHP with a record: it changes the caller's object.
SUB Deposit (acc AS Account, amount#)
    acc.balance = acc.balance + amount#
    acc.opened.day = acc.opened.day + 1
END SUB

FUNCTION Owner$ (acc AS Account)
    Owner$ = RTRIM$(acc.owner)
END FUNCTION
