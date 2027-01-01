<?php
$s = 0;
$i = 0;
while ($i < 2000000) {
    $s += $i % 7;
    $i++;
}
echo $s, "\n";
