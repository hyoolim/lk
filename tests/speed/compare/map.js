const m = new Map();
let i = 0;
while (i < 200000) {
    const k = String(i % 1000);
    m.set(k, (m.get(k) ?? 0) + 1);
    i = i + 1;
}
console.log(m.size);
