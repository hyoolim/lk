// Prints what numbers.madi prints in a build for browsers: node browser.cjs path/to/madi.js
const fs = require('fs'), path = require('path');
const start = require(path.resolve(process.argv[2]));

start({ print: line => process.stdout.write(line + '\n') }).then(m => {
  m.FS.writeFile('/numbers.madi', fs.readFileSync(path.join(__dirname, 'numbers.madi')));
  try {
    m.callMain(['-l', '/stdlib', '/numbers.madi']);
  } catch (e) {
    if (e?.name !== 'ExitStatus' || e.status !== 0) throw e;
  }
}).catch(e => { console.error(e); process.exitCode = 1; });
