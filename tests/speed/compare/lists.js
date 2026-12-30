const numbers = [];
let i = 0;
while (i < 200000) {
    numbers.push(i);
    i = i + 1;
}
console.log(numbers.map((v) => v * 2).filter((v) => v % 3 === 0).length);
