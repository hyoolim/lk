<?php
$m = [];
$i = 0;
while ($i < 200000) {
    $k = (string) ($i % 1000);
    $m[$k] = ($m[$k] ?? 0) + 1;
    $i++;
}
echo count($m), "\n";
