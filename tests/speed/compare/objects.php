<?php
class P
{
    public function __construct(public $x, public $y)
    {
    }

    public function plus($o)
    {
        return new P($this->x + $o->x, $this->y + $o->y);
    }
}

$a = new P(1, 2);
$b = new P(2, 3);
$i = 0;
while ($i < 200000) {
    $a = $a->plus($b);
    $i++;
}
echo $a->x, "\n";
