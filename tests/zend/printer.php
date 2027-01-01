<?php
// LPRINT into a file: WIDTH LPRINT and LPOS.
$file = tempnam(sys_get_temp_dir(), 'lpt');
ini_set('pasic.lpt1', $file);
include __DIR__ . '/printer.inc.bas';
echo "--- printed:\n", file_get_contents($file);
unlink($file);
