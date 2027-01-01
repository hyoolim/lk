<?php
$numbers = [];
$i = 0;
while ($i < 200000) {
    $numbers[] = $i;
    $i++;
}
echo count(array_filter(array_map(fn($v) => $v * 2, $numbers), fn($v) => $v % 3 === 0)), "\n";
