<?php
class Parser
{
    private $pos = 0;
    private $size;

    public function __construct(private $text)
    {
        $this->size = strlen($text);
    }

    public function value()
    {
        $this->skip();

        switch ($this->text[$this->pos]) {
            case '"':
                return $this->word();
            case '{':
                return $this->map();
            case '[':
                return $this->list();
            case 't':
                $this->pos += 4;
                return true;
            case 'f':
                $this->pos += 5;
                return false;
            case 'n':
                $this->pos += 4;
                return null;
            default:
                return $this->number();
        }
    }

    private function skip()
    {
        while ($this->pos < $this->size && ($this->text[$this->pos] === ' ' || $this->text[$this->pos] === "\n")) {
            $this->pos++;
        }
    }

    private function word()
    {
        $this->pos++;
        $start = $this->pos;
        $escaped = false;
        while ($this->text[$this->pos] !== '"') {
            if ($this->text[$this->pos] === '\\') {
                $this->pos++;
                $escaped = true;
            }
            $this->pos++;
        }
        $s = substr($this->text, $start, $this->pos - $start);
        $this->pos++;
        return $escaped ? str_replace('\\"', '"', $s) : $s;
    }

    private function number()
    {
        $start = $this->pos;
        $dot = false;
        while ($this->pos < $this->size && !str_contains(',]} ', $this->text[$this->pos])) {
            if ($this->text[$this->pos] === '.') {
                $dot = true;
            }
            $this->pos++;
        }
        $s = substr($this->text, $start, $this->pos - $start);
        return $dot ? (float) $s : (int) $s;
    }

    private function map()
    {
        $m = [];
        $this->pos++;
        $this->skip();
        while ($this->text[$this->pos] !== '}') {
            $this->skip();
            $k = $this->word();
            $this->skip();
            $this->pos++;
            $m[$k] = $this->value();
            $this->skip();
            if ($this->text[$this->pos] === ',') {
                $this->pos++;
            }
        }
        $this->pos++;
        return $m;
    }

    private function list()
    {
        $items = [];
        $this->pos++;
        $this->skip();
        while ($this->text[$this->pos] !== ']') {
            $items[] = $this->value();
            $this->skip();
            if ($this->text[$this->pos] === ',') {
                $this->pos++;
            }
        }
        $this->pos++;
        return $items;
    }
}

$parts = [];
for ($i = 0; $i < 1500; $i++) {
    $parts[] = '{"id": ' . $i . ', "name": "item \\"' . ($i * 7919 % 1000) . '\\"", "price": ' . ($i % 50) .
        '.25, "tags": ["red", "large"], "open": true, "more": null}';
}
$text = '[' . implode(",\n ", $parts) . ']';
$items = (new Parser($text))->value();
echo strlen($text), ' ', count($items), ' ', $items[7]['name'], ' ', array_sum(array_column($items, 'id')), "\n";
