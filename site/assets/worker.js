// The page's interpreter: this file follows lunula.js and session.js in lunula-worker.js, which runs as a worker
// so that a program that never ends can be stopped (the page ends the worker) without freezing the page.
//   in:  {id, mode: "cell" | "forms", src}
//   out: {id, res}     res as session.js gives it; {ready: true} once the interpreter has started
const session = lunulaSession(Lunula);
session.then(() => postMessage({ ready: true }), e => postMessage({ failed: String(e) }));
onmessage = async e => {
  const s = await session, { id, mode, src } = e.data;
  postMessage({ id, res: mode === 'forms' ? s.forms(src) : s.cell(src) });
};
