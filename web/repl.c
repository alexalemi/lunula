// The whole language for a page: one function, source in, printed value out. What the program prints goes to stdout.
#define LN_NOCC
#define LN_LIB
#define LN_SWITCH
#define LN_DEEP 150000
#define LN_PEGDEEP 1000
#include "../lunula.c"
#include <emscripten.h>
static Buf out;
EMSCRIPTEN_KEEPALIVE const char*lunula_eval(const char*src){if(!vm)vm=vmnew();vm->cstack=(char*)__builtin_frame_address(0);if(!vm->stk){setenv("LN_EAGER","1",1);boot();} /* eager: forcing one lazy definition after another nests too deep for a browser's stack */
 out.n=0;bput(&out,"",0);V o=NIL;
 vm->io_vis=true; /* a page is a REPL: it is inside the host */
 if(eval_src(src,strlen(src),&o)){bs(&out,"!");bs(&out,errshow());}else{pr(&out,o,true);dec(o);}fflush(stdout);return out.s;}
