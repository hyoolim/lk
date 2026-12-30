class P {
    constructor(x, y) {
        this.x = x;
        this.y = y;
    }

    plus(o) {
        return new P(this.x + o.x, this.y + o.y);
    }
}

let a = new P(1, 2);
const b = new P(2, 3);
let i = 0;
while (i < 200000) {
    a = a.plus(b);
    i = i + 1;
}
console.log(a.x);
