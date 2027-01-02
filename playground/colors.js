// Colors the code in an editor. This stays in JavaScript, since it runs at every key. editors/ has a grammar
// that colors the same things.
//
// colorCode(code) gives a list for each line, with [class, text, position in the code] for each part of it. The
// classes are c for comments, s for text, n for numbers, w for keywords, v for True and the like, t for types,
// and d for a name where it's made. The rest has none
// Words that a program is built from only count where they do that, so they can still be names of something else
const KEYWORD=/^(if|else|while|loop|break|leave|redo|retry|return|throw|try|catch|finally|raise|rescue|once|use|needs)$/,BEFORE_BLOCK=/^(type|action)$/,
 BEFORE_CALL=/^(on|every|always|never|eventually)$/,CONSTANT=/^(True|False|Nil|SCOPE|SELF|HERE)$/;
const is_keyword=(word,rest)=>KEYWORD.test(word)||BEFORE_BLOCK.test(word)&&/^ *\{/.test(rest)||BEFORE_CALL.test(word)&&rest[0]==='(';
const colorCode=code=>{
 const lines=[[]],open=[];let at=0;
 const add=(look,text)=>{text.split('\n').forEach((part,i)=>{if(i){at++;lines.push([])}const line=lines.at(-1),last=line.at(-1);if(!part)return;
  if(last&&!look&&!last[0])last[1]+=part;else line.push([look,part,at]);at+=part.length})};
 // Text up to its end, or up to a { with a value in it. That's code until its }
 const text=(start,from)=>{const end=(start==="'"?/(?:[^'\\]|\\[^])*'?/y:/(?:[^"\\{]|\\[^])*["{]?/y);end.lastIndex=from;const found=end.exec(code)[0];
  if(start==='"'&&found.replace(/\\[^]/g,'').endsWith('{')){open.push('text');return[found.slice(0,-1),'{']}return[found,'']};
 const quoted=(start,before)=>{const[words,value]=text(start,at+before.length);add('s',before+words);add('',value)};
 const part=/#\*[^]*?(?:\*#|$)|#.*|0_c(?:\\?[^])|["']|`[^\s{}\[\]();`'".]+|0x[\da-f]+|\d[\d_]*(?:\.\d[\d_]*)?(?:e-?\d+)?|[\p{L}_][\p{L}\p{N}_]*[?!]?|[^]/uy;
 while(at<code.length){part.lastIndex=at;let word=part.exec(code)[0];
  // A first line with # is only that line, as in #!
  if(!at&&word.startsWith('#'))word=word.split('\n')[0];
  const first=word[0],before=code[at-1],rest=code.slice(at+word.length,at+word.length+80);
  if(first==='#')add('c',word);
  else if(first==='"'||first==="'")quoted(first,first);
  else if(first==='`'&&word.length>1||word.startsWith('0_c')&&word.length>3)add('s',word);
  else if(/\d/.test(first))add('n',word);
  else if(/[\p{L}_]/u.test(first))add(
   /^ *(:=|\+= *\{|: *[\w.?]+(\([^()\n]*\))? *:=)/.test(rest)?'d':before==='.'||before==='~'&&KEYWORD.test(word)?'':is_keyword(word,rest)?'w':CONSTANT.test(word)?'v':/\p{Lu}/u.test(first)?'t':'',word);
  else{add('',word);
   if(first==='{')open.push('code');
   else if(first==='}'&&open.pop()==='text')quoted('"','')}}
 return lines};
