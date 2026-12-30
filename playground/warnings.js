// Shows what madi check finds while a program is being edited. Pages have this in them, see build.sh.
// The check has a worker of its own, which only starts at the first edit. So it never slows down or
// stops the program, and a check that takes too long is dropped.
//
// watch(js, box, go) gives a function that takes the code and the name of the language. js is the text
// of madi.js, box is the element for the list, and go(line) is what pressing one of them does. The
// function also takes null, for a program that nobody has changed. changed(lines) gets the numbers
const watchCode=(js,box,go,changed=()=>{})=>{
 const runner=`let out=[],m;const started=MadiVM({print:s=>out.push(s),printErr(){}});
onmessage=async e=>{if(!m){m=await started;m._check_start()}out=[];m.FS.writeFile('/code.madi',e.data.code);m.FS.writeFile('/program',e.data.program);m._check_run();postMessage(out)}`;
 const url=URL.createObjectURL(new Blob([js+'\n'+runner],{type:'text/javascript'}));
 let worker=null,busy=null,next=null,timer,limit,shown='';
 const show=found=>{const key=JSON.stringify(found);if(key===shown)return;shown=key;box.hidden=!found.length;
  box.replaceChildren(...found.map(([line,text])=>{const li=document.createElement('li'),b=document.createElement('button'),at=document.createElement('b');
   b.type='button';at.textContent=`Line ${line} `;b.append(at,text);b.onclick=()=>go(line);li.append(b);return li}));
  changed(found.map(f=>f[0]))};
 const drop=()=>{clearTimeout(limit);worker?.terminate();worker=busy=null;if(next)send()};
 const send=()=>{if(busy||!next)return;busy=next;next=null;
  if(!worker){worker=new Worker(url);worker.onerror=e=>{e.preventDefault();drop()};
   worker.onmessage=e=>{clearTimeout(limit);const job=busy;busy=null;
    // Something newer is on its way, so this is about code that isn't there anymore
    if(!next&&!job.old)show(e.data.map(l=>l.split('\t')).filter(p=>p[0]==='warning').map(p=>[+p[1],p[2]]));send()}}
  limit=setTimeout(drop,20000);worker.postMessage(busy)};
 return(code,program)=>{clearTimeout(timer);next=null;if(busy)busy.old=true;
  if(code==null)return show([]);
  timer=setTimeout(()=>{next={code,program};send()},500)}};
