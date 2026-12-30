let s = 0;
let i = 0;
while (i < 2000000) {
    s = s + i % 7;
    i = i + 1;
}
console.log(s);
