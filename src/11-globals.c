// ───── Globals
// std: the prelude's own definition; src: its source, when calls to it are copied in place
static bool prelude_uses(V s);typedef struct Glob{V sym,v;bool macro,closed,inlined,std,declared;V src,lazy;V imp,form,uses;Proto*srcp;struct Tm*tm;bool lz,txt;u32 gsd,hyd;}Glob; /* lz: a function of the prelude kept for later; txt, gsd, hyd: it was compiled from its text, and that compile itself made so many names (gsn) and marks (hynext) */ /* srcp: what the fn its def gave it was compiled to; tm: that fn's body for the pass to copy (tcall), while the name holds it */ /* imp: the *names* a function is passed for you (0: none); form: its def, to compile again when a callee's change; uses: [name imp] of the globals it named *//* lazy: a prelude defn not compiled yet */
static void force(int g);
NI static void fdep(int g){if(g+1==vm->fcur)return;if(vm->nfdep+2>vm->cfdep){vm->cfdep=vm->cfdep?vm->cfdep*2:1024;vm->fdep=realloc(vm->fdep,4ull*vm->cfdep);}vm->fdep[vm->nfdep++]=(u32)vm->fcur-1;vm->fdep[vm->nfdep++]=(u32)g;}
static int gfind(V s){u32 i=s>>3;int g=i<vm->csymglob?vm->symglob[i]-1:-1;if(g>=0){if(UN(vm->fcur)&&vm->gl[g].lz)fdep(g);if(UN(vm->gl[g].lazy!=NIL))force(g);}return g;}
static int gfindq(V s){u32 i=HB(s)>>3;return i<vm->csymglob?vm->symglob[i]-1:-1;} /* without loading it */
NI static void watched(V x);static int gslot(V s){s=HB(s);int g=gfind(s);if(g>=0)return g;u32 i=s>>3;
 if(i>=vm->csymglob){u32 c=i*2+256;vm->symglob=realloc(vm->symglob,c*sizeof(int));memset(vm->symglob+vm->csymglob,0,(c-vm->csymglob)*sizeof(int));vm->csymglob=c;}
 if(vm->ngl==vm->cgl){vm->cgl=vm->cgl?vm->cgl*2:256;vm->gl=realloc(vm->gl,vm->cgl*sizeof*vm->gl);}vm->gl[vm->ngl]=(Glob){s,HOLE,false,false,false,false,false,NIL,NIL,0,0,0};vm->symglob[i]=vm->ngl+1;return vm->ngl++;}

