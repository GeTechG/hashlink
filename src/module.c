/*
 * Copyright (C)2015-2016 Haxe Foundation
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */
#include <hl.h>
#include <hlmodule.h>
#include <jit.h>

#ifdef HL_WIN
#	undef _GUID
#	include <windows.h>
EXTERN_C IMAGE_DOS_HEADER __ImageBase;
#	define dlopen(l,p)		(void*)( (l) ? LoadLibraryA(l) : (HMODULE)&__ImageBase)
#	define dlsym(h,n)		GetProcAddress((HANDLE)h,n)
#	define dlclose(h)		FreeLibrary((HMODULE)h)
#else
#	include <dlfcn.h>
#endif

#define HOT_RELOAD_EXTRA_GLOBALS 4096

#ifdef __GNUC__
#	define STACK_WALK_C_FRAMES
#endif

HL_API void hl_prim_not_loaded( const uchar *err );


static hl_module **cur_modules = NULL;
static int modules_count = 0;

static bool module_resolve_pos( hl_module *m, void *addr, int *fidx, int *fpos ) {
	int code_pos = ((int)(int_val)((unsigned char*)addr - (unsigned char*)m->jit_code));
	int min, max;
	hl_debug_infos *dbg;
	hl_function *fdebug;
	if( m->jit_debug == NULL )
		return false;
	// lookup function from code pos
	min = 0;
	max = m->code->nfunctions;
	while( min < max ) {
		int mid = (min + max) >> 1;
		hl_debug_infos *p = m->jit_debug + mid;
		if( p->start <= code_pos )
			min = mid + 1;
		else
			max = mid;
	}
	if( min == 0 )
		return false; // hl_callback
	do {
		min--;
		*fidx = min;
		dbg = m->jit_debug + min;
		fdebug = m->code->functions + min;
	} while( !dbg->offsets );
	// lookup inside function
	min = 0;
	max = fdebug->nops;
	code_pos -= dbg->start;
	while( min < max ) {
		int mid = (min + max) >> 1;
		int offset = dbg->large ? ((int*)dbg->offsets)[mid] : ((unsigned short*)dbg->offsets)[mid];
		if( offset < code_pos )
			min = mid + 1;
		else
			max = mid;
	}
	if( min == 0 )
		return false; // ???
	*fpos = min - 1;
	return true;
}

hl_module **hl_get_modules( int *count ) {
	*count = modules_count;
	return cur_modules;
}

uchar *hl_module_resolve_symbol_full( void *addr, uchar *out, int *outSize, int **r_debug_addr ) {
	int *debug_addr;
	int file, line;
	int pos = 0;
	int fidx, fpos;
	hl_function *fdebug;
	int i;
	hl_module *m = NULL;
	for(i=0;i<modules_count;i++) {
		m = cur_modules[i];
		if( addr >= m->jit_code && addr <= (void*)((char*)m->jit_code + m->codesize) ) break;
	}
	if( i == modules_count )
		return NULL;
	if( !module_resolve_pos(m,addr,&fidx,&fpos) )
		return NULL;
	// extract debug info
	fdebug = m->code->functions + fidx;
	debug_addr = fdebug->debug + ((fpos&0xFFFF) * 2);
	file = debug_addr[0];
	line = debug_addr[1];
	if( r_debug_addr ) {
		*r_debug_addr = debug_addr;
		if( file < 0 ) return NULL; // already cached
	}
	int size = out ? *outSize : 0;
	if( size <= 0 )
		return NULL;
	if( fdebug->obj )
		pos += usprintf(out,size - pos,USTR("%s.%s("),fdebug->obj->name,fdebug->field.name);
	else if( fdebug->field.ref )
		pos += usprintf(out,size - pos,USTR("%s.~%s.%d("),fdebug->field.ref->obj->name, fdebug->field.ref->field.name, fdebug->ref);
	else
		pos += usprintf(out,size - pos,USTR("fun$%d("),fdebug->findex);
	// keep one char for the terminator, and don't trust the count returned for a cut surrogate pair
	hl_from_utf8(out + pos,size - pos - 1,m->code->debugfiles[file&0x7FFFFFFF]);
	pos += (int)ustrlen(out + pos);
	pos += usprintf(out + pos, size - pos, USTR(":%d)"), line);
	*outSize = pos;
	return out;
}

static uchar *module_resolve_symbol( void *addr, uchar *out, int *outSize ) {
	return hl_module_resolve_symbol_full(addr,out,outSize,NULL);
}

static bool module_is_jit_code( void *addr, bool functions_only ) {
	for(int i=0;i<modules_count;i++) {
		hl_module *m = cur_modules[i];
		unsigned char *code = m->jit_code;
		int code_size = m->codesize;
		if( functions_only && m->jit_debug ) {
			int s = m->jit_debug[0].start;
			code += s;
			code_size -= s;
		}
		if( addr >= (void*)code && addr < (void*)(code + code_size) )
			return true;
	}
	return false;
}

static void **walk_at( void *p, void *stack_base, void *copy ) {
	return copy ? (void**)((char*)copy + ((char*)p - (char*)stack_base)) : (void**)p;
}

bool hl_module_is_call_site( void *ret ) {
#if defined(_M_X64) || defined(__x86_64__)
	unsigned char *p = (unsigned char*)ret;
	int k;
	if( !module_is_jit_code(ret,true) || !module_is_jit_code((char*)ret - 8,true) ) return false;
	if( p[-5] == 0xE8 ) return true;
	for(k=2;k<=7;k++) {
		int reg = (p[-k+1] >> 3) & 7;
		if( p[-k] == 0xFF && (reg == 2 || reg == 3) ) return true;
	}
	return false;
#elif defined(_M_ARM64) || defined(__aarch64__)
	unsigned int ins;
	if( ((int_val)ret) & 3 ) return false;
	if( !module_is_jit_code(ret,true) || !module_is_jit_code((char*)ret - 4,true) ) return false;
	ins = ((unsigned int*)ret)[-1];
	// BL imm26 / BLR Xn
	return (ins & 0xFC000000) == 0x94000000 || (ins & 0xFFFFFC1F) == 0xD63F0000;
#else
	return false;
#endif
}

static int frame_chain( void **fp, void *stack_base, void *stack_top, void *copy, int max, bool *clean ) {
	int n = 0;
	*clean = false;
	while( n < max ) {
		void **rec;
		void *ret, *next;
		if( (void*)fp < stack_base || (void*)(fp + 2) > stack_top ) break;
		if( ((int_val)fp) & (sizeof(void*) - 1) ) break;
		rec = walk_at(fp,stack_base,copy);
		next = rec[0];
		ret = rec[1];
		if( next <= (void*)fp || next >= stack_top ) break;
		if( !hl_module_is_call_site(ret) ) {
			*clean = !module_is_jit_code(ret,true);
			break;
		}
		n++;
		fp = (void**)next;
	}
	return n;
}

int hl_module_capture_stack_walk( void *pc, void *fp, void *stack_base, void *stack_top, void *copy, void **out, int size ) {
	void **scan = (void**)stack_base;
	int count = 0;
	bool have = module_is_jit_code(pc,true);
	if( !out ) size = 0x7FFFFFFF;
	while( count < size ) {
		void **rec;
		void *ret, *next;
		if( !have ) {
			void **a = scan;
			bool clean = false;
			while( (void*)(a + 2) <= stack_top ) {
				int n = frame_chain(a,stack_base,stack_top,copy,3,&clean);
				if( n >= 2 || (n == 1 && clean) ) break;
				a++;
			}
			if( (void*)(a + 2) > stack_top ) break;
			{
				void **b = a;
				while( b > scan ) {
					void *v = walk_at(b - 1,stack_base,copy)[0];
					b--;
					if( hl_module_is_call_site(v) ) {
						if( out ) out[count] = v;
						count++;
						break;
					}
				}
				if( count == size ) break;
			}
			rec = walk_at(a,stack_base,copy);
			pc = rec[1];
			fp = rec[0];
			scan = a + 1;
			have = true;
		}
		if( out ) out[count] = pc;
		count++;
		if( fp < stack_base || (void*)((char*)fp + 2 * sizeof(void*)) > stack_top ) break;
		rec = walk_at(fp,stack_base,copy);
		next = rec[0];
		ret = rec[1];
		if( next <= fp || next >= stack_top ) break;
		if( module_is_jit_code(ret,true) ) {
			pc = ret;
			fp = next;
		} else {
			scan = (void**)((char*)fp + 2 * sizeof(void*));
			have = false;
		}
	}
	return count;
}

#ifdef WIN64_UNWIND_TABLES

// x64 registers numbering used by the unwind codes
#define UREG_RSP	4
#define UREG_RBP	5

#ifdef HL_VCC
#	define UNWIND_SEH_GUARD
#endif

static bool unwind_read( void *addr, void *stack_base, void *stack_top, void *copy, void **out ) {
	if( addr < stack_base || (char*)addr + sizeof(void*) > (char*)stack_top || (((int_val)addr) & (sizeof(void*) - 1)) ) return false;
	*out = *walk_at(addr,stack_base,copy);
	return true;
}

/*
	Unwinds one native frame with the x64 unwind tables, reading the stack (or its copy) ourselves :
	RtlVirtualUnwind would read the live stack of a thread that is either suspended (deadlock risk)
	or already resumed. regs[] holds the nonvolatile registers, rsp being *sp.
*/
static bool unwind_native_frame( void **pc, char **sp, void **regs, bool leaf, void *stack_base, void *stack_top, void *copy ) {
	DWORD64 base;
	PRUNTIME_FUNCTION f = RtlLookupFunctionEntry((DWORD64)*pc, &base, NULL);
	char *rsp = *sp;
	if( !f ) {
		// leaf function without unwind data : the return address is at the top of the stack
		if( !leaf || !unwind_read(rsp,stack_base,stack_top,copy,pc) ) return false;
		*sp = rsp + sizeof(void*);
		return true;
	}
	if( leaf ) {
		// stopped inside an epilog : the prolog is partly undone, emulate the remaining instructions
		unsigned char *p = (unsigned char*)*pc;
		char *esp = rsp;
		void *eregs[16];
		bool ok = true;
		memcpy(eregs,regs,sizeof(eregs));
		if( p[0] == 0x48 && p[1] == 0x83 && p[2] == 0xC4 ) {
			esp += (signed char)p[3];
			p += 4;
		} else if( p[0] == 0x48 && p[1] == 0x81 && p[2] == 0xC4 ) {
			esp += *(int*)(p + 3);
			p += 7;
		} else if( (p[0] & 0xFE) == 0x48 && p[1] == 0x8D && ((p[2] >> 3) & 7) == UREG_RSP && (p[2] >> 6) != 0 && (p[2] >> 6) != 3 && (p[2] & 7) != UREG_RSP ) {
			// lea rsp, [reg + disp]
			int reg = (p[2] & 7) | ((p[0] & 1) << 3);
			int mod = p[2] >> 6;
			esp = (char*)eregs[reg] + (mod == 1 ? (signed char)p[3] : *(int*)(p + 3));
			p += mod == 1 ? 4 : 7;
		}
		while( ok ) {
			int reg;
			if( p[0] >= 0x58 && p[0] <= 0x5F ) {
				reg = p[0] - 0x58;
				p++;
			} else if( p[0] == 0x41 && p[1] >= 0x58 && p[1] <= 0x5F ) {
				reg = p[1] - 0x58 + 8;
				p += 2;
			} else
				break;
			ok = unwind_read(esp,stack_base,stack_top,copy,&eregs[reg]);
			esp += sizeof(void*);
		}
		// a jump only ends an epilog (tail call) after the stack was restored, otherwise it's just a jump
		bool restored = p != (unsigned char*)*pc;
		if( ok && (p[0] == 0xC3 || p[0] == 0xC2 || (p[0] == 0xF3 && p[1] == 0xC3) || (restored && (p[0] == 0xE9 || p[0] == 0xEB || (p[0] == 0x48 && p[1] == 0xFF && p[2] == 0x25)))) ) {
			if( !unwind_read(esp,stack_base,stack_top,copy,pc) ) return false;
			memcpy(regs,eregs,sizeof(eregs));
			*sp = esp + sizeof(void*);
			return true;
		}
	}
	unsigned char *info = (unsigned char*)(base + f->UnwindData);
	unsigned int prolog_offset = (unsigned int)((DWORD64)*pc - (base + f->BeginAddress));
	char *frame = rsp;
	while( true ) {
		int flags = info[0] >> 3;
		int ncodes = info[2];
		int freg = info[3] & 15;
		int foffset = info[3] >> 4;
		unsigned short *codes = (unsigned short*)(info + 4);
		// codes are only partly executed while still inside the prolog
		if( prolog_offset >= info[1] ) prolog_offset = 0xFFFFFFFF;
		if( freg ) {
			bool fp_set = prolog_offset == 0xFFFFFFFF;
			for(int i=0;i<ncodes && !fp_set;i++)
				if( ((codes[i] >> 8) & 15) == 3 && (unsigned int)(codes[i] & 0xFF) <= prolog_offset ) fp_set = true;
			if( fp_set ) frame = (char*)regs[freg] - foffset * 16;
		}
		for(int i=0;i<ncodes;) {
			int offset = codes[i] & 0xFF;
			int op = (codes[i] >> 8) & 15;
			int opinfo = codes[i] >> 12;
			int size;
			switch( op ) {
			case 1: size = opinfo ? 3 : 2; break;
			case 4: case 6: case 8: size = 2; break;
			case 5: case 7: case 9: size = 3; break;
			default: size = 1; break;
			}
			if( i + size > ncodes ) return false;
			if( prolog_offset != 0xFFFFFFFF && offset > (int)prolog_offset ) {
				i += size;
				continue;
			}
			switch( op ) {
			case 0: // PUSH_NONVOL
				if( !unwind_read(rsp,stack_base,stack_top,copy,&regs[opinfo]) ) return false;
				rsp += sizeof(void*);
				break;
			case 1: // ALLOC_LARGE
				rsp += opinfo ? (codes[i+1] | ((unsigned int)codes[i+2] << 16)) : codes[i+1] * 8;
				break;
			case 2: // ALLOC_SMALL
				rsp += opinfo * 8 + 8;
				break;
			case 3: // SET_FPREG
				rsp = frame;
				break;
			case 4: // SAVE_NONVOL
				if( !unwind_read(frame + codes[i+1] * 8,stack_base,stack_top,copy,&regs[opinfo]) ) return false;
				break;
			case 5: // SAVE_NONVOL_FAR
				if( !unwind_read(frame + (codes[i+1] | ((unsigned int)codes[i+2] << 16)),stack_base,stack_top,copy,&regs[opinfo]) ) return false;
				break;
			case 10: // PUSH_MACHFRAME
				if( opinfo ) rsp += sizeof(void*);
				if( !unwind_read(rsp,stack_base,stack_top,copy,pc) ) return false;
				if( !unwind_read(rsp + 3 * sizeof(void*),stack_base,stack_top,copy,(void**)sp) ) return false;
				return true;
			default: // xmm saves and version 2 epilog descriptions
				break;
			}
			i += size;
		}
		if( !(flags & UNW_FLAG_CHAININFO) ) break;
		PRUNTIME_FUNCTION chained = (PRUNTIME_FUNCTION)&codes[(ncodes + 1) & ~1];
		info = (unsigned char*)(base + chained->UnwindData);
		prolog_offset = 0xFFFFFFFF;
	}
	if( !unwind_read(rsp,stack_base,stack_top,copy,pc) ) return false;
	*sp = rsp + sizeof(void*);
	return true;
}

/*
	Captures the stack of a thread from a full register context : native frames are unwound with
	the x64 unwind tables, JIT frames by following their frame pointers. Unlike scanning the stack,
	this can't be fooled by stale frames left in the stack by previous calls.
*/
int hl_module_capture_stack_unwind( void *pc, void *sp, void **regs, bool leaf, void *stack_base, void *stack_top, void *copy, void **out, int size ) {
	volatile int count = 0;
	char *rsp = (char*)sp;
	if( !out ) size = 0x7FFFFFFF;
#ifdef UNWIND_SEH_GUARD
	__try {
#endif
	while( count < size && pc ) {
		if( module_is_jit_code(pc,false) ) {
			void **fp = (void**)regs[UREG_RBP];
			if( (char*)fp < rsp ) fp = NULL; // not a frame of this stack part
			if( module_is_jit_code(pc,true) ) {
				if( out ) out[count] = pc;
				count++;
			}
			// stopped before the frame is set (push rbp / mov rbp,rsp) or after it is undone (ret) :
			// rbp is still the caller one, so get the caller return address from the stack top
			if( leaf ) {
				unsigned char *p = (unsigned char*)pc;
				void *ret = NULL;
				if( p[0] == 0x55 || p[0] == 0xC3 )
					unwind_read(rsp,stack_base,stack_top,copy,&ret);
				else if( p[-1] == 0x55 && p[0] == 0x48 && ((p[1] == 0x89 && p[2] == 0xE5) || (p[1] == 0x8B && p[2] == 0xEC)) )
					unwind_read(rsp + sizeof(void*),stack_base,stack_top,copy,&ret);
				if( ret && module_is_jit_code(ret,true) && count < size ) {
					if( out ) out[count] = ret;
					count++;
				}
			}
			leaf = false;
			pc = NULL;
			while( count < size ) {
				void *next, *ret;
				if( !unwind_read(fp,stack_base,stack_top,copy,&next) || !unwind_read(fp + 1,stack_base,stack_top,copy,&ret) ) break;
				if( module_is_jit_code(ret,false) ) {
					if( (void**)next <= fp || next >= stack_top ) break;
					if( module_is_jit_code(ret,true) ) {
						if( out ) out[count] = ret;
						count++;
					}
					fp = (void**)next;
					continue;
				}
				// returning into native code : unwind it from the JIT frame end.
				// The saved rbp is any value the native code had in it, not necessarily a frame
				pc = ret;
				rsp = (char*)(fp + 2);
				regs[UREG_RBP] = next;
				break;
			}
			continue;
		}
		char *prev = rsp;
		if( !unwind_native_frame(&pc,&rsp,regs,leaf,stack_base,stack_top,copy) ) break;
		if( rsp <= prev ) break;
		leaf = false;
	}
#ifdef UNWIND_SEH_GUARD
	} __except( GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH ) {
	}
#endif
	return count;
}

#endif

#ifdef WIN64_UNWIND_TABLES
static int module_jit_function( DWORD64 ip ) {
	for(int i=0;i<modules_count;i++) {
		hl_module *m = cur_modules[i];
		DWORD64 code = (DWORD64)m->jit_code;
		if( ip < code || ip >= code + m->codesize ) continue;
		DWORD offs = (DWORD)(ip - code);
		PRUNTIME_FUNCTION t = m->unwind_table;
		int lo = 0, hi = m->unwind_table_size;
		while( lo < hi ) {
			int mid = (lo + hi) >> 1;
			if( offs < t[mid].BeginAddress )
				hi = mid;
			else if( offs >= t[mid].EndAddress )
				lo = mid + 1;
			else
				return offs - t[mid].BeginAddress >= ((unsigned char*)code)[1] ? 1 : 2;
		}
		return -1;
	}
	return 0;
}
#endif

int hl_module_capture_stack( void **stack, int size ) {
#ifdef WIN64_UNWIND_TABLES
	CONTEXT context;
	RtlCaptureContext(&context);
	int count = 0;
	while(true) {
		DWORD64 ip = context.Rip;
		int jit = module_jit_function(ip);
		if( jit < 0 )
			break;
		if( jit ) {
			if( stack && count == size )
				break;
			if( stack )
				stack[count++] = (void*)ip;
			else
				count++;
			if( stack && count == size )
				break;
		}
		if( jit == 1 ) {
			DWORD64 *fp = (DWORD64*)context.Rbp;
			context.Rip = fp[1];
			context.Rsp = (DWORD64)(fp + 2);
			context.Rbp = fp[0];
		} else {
			DWORD64 base;
			PRUNTIME_FUNCTION fn_entry = RtlLookupFunctionEntry(ip, &base, NULL);
			if( !fn_entry )
				break;
			void *handler_data;
			ULONG64 establisher_frame;
			RtlVirtualUnwind(0, base, ip, fn_entry, &context, &handler_data, &establisher_frame, NULL);
		}
		if( context.Rip == 0 )
			break;
	}
	return count;
#else
	void *stack_top = hl_get_thread()->stack_top;
	void *pc = NULL, *fp = NULL;
#	ifdef STACK_WALK_C_FRAMES
	void **cur = (void**)__builtin_frame_address(0);
	bool from_stub = false;
	int depth = 0;
	while( depth++ < 64 ) {
		void **next;
		void *ret;
		if( (void*)cur < (void*)&stack || (void*)(cur + 2) > stack_top || (((int_val)cur) & (sizeof(void*) - 1)) ) break;
		next = (void**)cur[0];
		ret = cur[1];
		if( next <= cur || (void*)next >= stack_top ) break;
		if( module_is_jit_code(ret,true) ) {
			// null access stubs are reached with push+jmp
			if( from_stub || hl_module_is_call_site(ret) ) {
				pc = ret;
				fp = next;
			}
			break;
		}
		from_stub = module_is_jit_code(ret,false);
		cur = next;
	}
#	endif
	return hl_module_capture_stack_walk(pc, fp, (void**)&stack, stack_top, NULL, stack, size);
#endif
}

static bool module_capture_break_context( void **rip, void **regs ) {
#ifdef WIN64_UNWIND_TABLES
	CONTEXT c;
	RtlCaptureContext(&c);
	while( true ) {
		bool null_stub = false;
		for(int i=0;i<modules_count;i++)
			for(int k=0;k<2;k++)
				if( (unsigned char*)c.Rip == (unsigned char*)cur_modules[i]->jit_code + hl_jit_null_rets[k] ) null_stub = true;
		if( null_stub ) {
			void **frame = (void**)c.Rbp;
			*rip = frame[1];
			memcpy(regs, frame - hl_jit_stub_regs, hl_jit_stub_regs * sizeof(void*));
			return true;
		}
		if( module_is_jit_code((void*)c.Rip,false) ) break;
		DWORD64 base;
		PRUNTIME_FUNCTION fn_entry = RtlLookupFunctionEntry(c.Rip, &base, NULL);
		if( !fn_entry ) return false;
		void *handler_data;
		ULONG64 establisher_frame;
		RtlVirtualUnwind(0, base, c.Rip, fn_entry, &c, &handler_data, &establisher_frame, NULL);
		if( c.Rip == 0 ) return false;
	}
	*rip = (void*)c.Rip;
	regs[0] = (void*)c.Rax; regs[1] = (void*)c.Rcx; regs[2] = (void*)c.Rdx; regs[3] = (void*)c.Rbx;
	regs[4] = (void*)c.Rsp; regs[5] = (void*)c.Rbp; regs[6] = (void*)c.Rsi; regs[7] = (void*)c.Rdi;
	regs[8] = (void*)c.R8; regs[9] = (void*)c.R9; regs[10] = (void*)c.R10; regs[11] = (void*)c.R11;
	regs[12] = (void*)c.R12; regs[13] = (void*)c.R13; regs[14] = (void*)c.R14; regs[15] = (void*)c.R15;
	for(int i=0;i<16;i++)
		regs[16+i] = (void*)((M128A*)&c.Xmm0)[i].Low;
	return true;
#else
	return false;
#endif
}

static void hl_module_types_dump( void (*fdump)( void *, int) ) {
	int ntypes = 0;
	int i, j, fcount = 0;
	for(i=0;i<modules_count;i++)
		ntypes += cur_modules[i]->code->ntypes;
	fdump(&ntypes,4);
	for(i=0;i<modules_count;i++) {
		hl_module *m = cur_modules[i];
		for(j=0;j<m->code->ntypes;j++) {
			hl_type *t = m->code->types[j];
			fdump(&t,sizeof(void*));
			if( t->kind == HFUN ) fcount++;
		}
	}
	fdump(&fcount,4);
	for(i=0;i<modules_count;i++) {
		hl_module *m = cur_modules[i];
		for(j=0;j<m->code->ntypes;j++) {
			hl_type *t = m->code->types[j];
			if( t->kind == HFUN ) {
				hl_type *ct = (hl_type*)&t->fun->closure_type;
				fdump(&ct,sizeof(void*));
			}
		}
	}
}

hl_module *hl_module_alloc( hl_code *c ) {
	int i;
	int gsize = 0;
	hl_module *m = (hl_module*)malloc(sizeof(hl_module));
	if( m == NULL )
		return NULL;
	memset(m,0,sizeof(hl_module));
	m->code = c;
	m->globals_indexes = (int*)malloc(sizeof(int)*c->nglobals);
	if( m->globals_indexes == NULL ) {
		hl_module_free(m);
		return NULL;
	}
	for(i=0;i<c->nglobals;i++) {
		gsize += hl_pad_size(gsize, c->globals[i]);
		m->globals_indexes[i] = gsize;
		gsize += hl_type_size(c->globals[i]);
	}
	m->globals_size = gsize;
	m->globals_data = (unsigned char*)malloc(gsize);
	if( m->globals_data == NULL ) {
		hl_module_free(m);
		return NULL;
	}
	memset(m->globals_data,0,gsize);
	m->functions_ptrs = (void**)malloc(sizeof(void*)*(c->nfunctions + c->nnatives));
	m->functions_indexes = (int*)malloc(sizeof(int)*(c->nfunctions + c->nnatives));
	m->ctx.functions_types = (hl_type**)malloc(sizeof(void*)*(c->nfunctions + c->nnatives));
	if( m->functions_ptrs == NULL || m->functions_indexes == NULL || m->ctx.functions_types == NULL ) {
		hl_module_free(m);
		return NULL;
	}
	memset(m->functions_ptrs,0,sizeof(void*)*(c->nfunctions + c->nnatives));
	memset(m->functions_indexes,0xFF,sizeof(int)*(c->nfunctions + c->nnatives));
	memset(m->ctx.functions_types,0,sizeof(void*)*(c->nfunctions + c->nnatives));
	hl_alloc_init(&m->ctx.alloc);
	m->ctx.functions_ptrs = m->functions_ptrs;
	return m;
}

void hl_module_null_function() {
	hl_error("Null function ptr");
}

static void append_fields( char **p, char *end, hl_type *t );

#define APPEND(c) if( *p < end ) *(*p)++ = c

// a signature that does not fit is cut, which also stops the recursion on a type that contains itself
static void append_type( char **p, char *end, hl_type *t ) {
	if( *p >= end ) return;
	*(*p)++ = TYPE_STR[t->kind];
	switch( t->kind ) {
	case HFUN:
		{
			int i;
			for(i=0;i<t->fun->nargs;i++)
				append_type(p,end,t->fun->args[i]);
			APPEND('_');
			append_type(p,end,t->fun->ret);
			break;
		}
	case HREF:
	case HNULL:
		append_type(p,end,t->tparam);
		break;
	case HOBJ:
		{
			append_fields(p, end, t);
			APPEND('_');
		}
		break;
	case HABSTRACT:
		{
			int max = (int)(end - *p);
			*p += utostr(*p,max < 100 ? max : 100,t->abs_name);
			APPEND('_');
		}
		break;
	default:
		break;
	}
}

static void append_fields( char **p, char *end, hl_type *t ) {
	int i;
	if( t->obj->super )
		append_fields(p, end, t->obj->super);
	for(i=0;i<t->obj->nfields;i++)
		append_type(p,end,t->obj->fields[i].t);
}

#define DISABLED_LIB_PTR ((void*)(int_val)2)
#define MISSING_LIB_PTR ((void*)(int_val)3)

// the module keeps the handle, for hl_module_free to close it (it stays open if there is no memory to keep it)
static void *open_library( hl_module *m, const char *file ) {
	void *h = dlopen(file,RTLD_LAZY);
	if( h != NULL && m->libs != NULL ) m->libs[m->nlibs++] = h;
	return h;
}

static void *resolve_library( hl_module *m, const char *lib, bool is_opt, bool strict ) {
	char tmp[256];
	void *h;

#	ifndef HL_CONSOLE
	static char *DISABLED_LIBS = NULL;
	if( !DISABLED_LIBS ) {
		DISABLED_LIBS = getenv("HL_DISABLED_LIBS");
		if( !DISABLED_LIBS ) DISABLED_LIBS = "";
	}
	char *disPart = strstr(DISABLED_LIBS, lib);
	if( disPart ) {
		disPart += strlen(lib);
		if( *disPart == 0 || *disPart == ',' )
			return DISABLED_LIB_PTR;
	}
#	endif

	if( strcmp(lib,"builtin") == 0 )
		return dlopen(NULL,RTLD_LAZY);

	if( strcmp(lib,"std") == 0 ) {
#	ifdef HL_WIN
#		ifdef HL_64
		h = open_library(m,"libhl64.dll");
		if( h == NULL ) h = open_library(m,"libhl.dll");
#		else
		h = open_library(m,"libhl.dll");
#		endif
		if( h == NULL && strict ) return MISSING_LIB_PTR;
		if( h == NULL && !is_opt ) hl_fatal1("Failed to load library %s","libhl.dll");
		return h;
#	else
		return RTLD_DEFAULT;
#	endif
	}

#	ifdef HL_64
	// a name that does not fit is not looked up cut
	h = snprintf(tmp,sizeof(tmp),"%s64.hdll",lib) < (int)sizeof(tmp) ? open_library(m,tmp) : NULL;
	if( h != NULL ) return h;
#	endif

	h = snprintf(tmp,sizeof(tmp),"%s.hdll",lib) < (int)sizeof(tmp) ? open_library(m,tmp) : NULL;
	if( h == NULL && strict ) return MISSING_LIB_PTR;
	if( h == NULL && !is_opt )
		hl_fatal1("Failed to load library %s",tmp);
	return h;
}

static void disabled_primitive() {
	hl_error("This library primitive has been disabled");
}

void hl_module_init_indexes( hl_module *m ) {
	int i;
	for(i=0;i<m->code->nfunctions;i++) {
		hl_function *f = m->code->functions + i;
		m->functions_indexes[f->findex] = i;
		m->ctx.functions_types[f->findex] = f->type;
	}
	for(i=0;i<m->code->nnatives;i++) {
		hl_native *n = m->code->natives + i;
		m->functions_indexes[n->findex] = i + m->code->nfunctions;
		m->ctx.functions_types[n->findex] = n->t;
	}
	for(i=0;i<m->code->ntypes;i++) {
		hl_type *t = m->code->types[i];
		switch( t->kind ) {
		case HOBJ:
		case HSTRUCT:
			t->obj->m = &m->ctx;
			t->obj->global_value = ((int)(int_val)t->obj->global_value) ? (void**)(int_val)(m->globals_data + m->globals_indexes[(int)(int_val)t->obj->global_value-1]) : NULL;
			{
				int j;
				for(j=0;j<t->obj->nproto;j++) {
					hl_obj_proto *p = t->obj->proto + j;
					hl_function *f = m->code->functions + m->functions_indexes[p->findex];
					if( m->functions_indexes[p->findex] >= m->code->nfunctions ) continue; // native
					f->obj = t->obj;
					f->field.name = p->name;
				}
				for(j=0;j<t->obj->nbindings;j++) {
					int fid = t->obj->bindings[j<<1];
					int mid = t->obj->bindings[(j<<1)|1];
					hl_obj_field *of = hl_obj_field_fetch(t,fid);
					switch( of->t->kind ) {
					case HFUN:
					case HDYN:
						{
							hl_function *f = m->code->functions + m->functions_indexes[mid];
							if( m->functions_indexes[mid] >= m->code->nfunctions ) break; // native
							f->obj = t->obj;
							f->field.name = of->name;
						}
						break;
					default:
						break;
					}
				}
			}
			break;
		case HENUM:
			hl_init_enum(t,&m->ctx);
			t->tenum->global_value = ((int)(int_val)t->tenum->global_value) ? (void**)(int_val)(m->globals_data + m->globals_indexes[(int)(int_val)t->tenum->global_value-1]) : NULL;
			break;
		case HVIRTUAL:
			hl_init_virtual(t,&m->ctx);
			break;
		default:
			break;
		}
	}
	if( m->code->version < 7 ) {
		// name the entry point first, so that its closures are named after it
		static hl_type_obj obj_entry = {0};
		hl_function *fent = m->code->functions + m->functions_indexes[m->code->entrypoint];
		obj_entry.name = USTR("");
		fent->obj = &obj_entry;
		fent->field.name = USTR("init");
		for(i=0;i<m->code->nfunctions;i++) {
			int k;
			hl_function *f = m->code->functions + i;
			hl_function *real_f = f;
			while( real_f && !real_f->obj ) real_f = real_f->field.ref;
			if( real_f == NULL ) continue;
			for(k=0;k<f->nops;k++) {
				hl_opcode *op = f->ops + k;
				switch( op->op ) {
				case OCall0:
				case OCall1:
				case OCall2:
				case OCall3:
				case OCall4:
				case OCallN:
				case OStaticClosure:
				case OInstanceClosure:
					if( m->functions_indexes[op->p2] < m->code->nfunctions ) {
						hl_function *floc = m->code->functions + m->functions_indexes[op->p2];
						if( floc->obj ) continue;
						floc->field.ref = real_f;
						floc->ref = real_f->ref++;
					}
					break;
				default:
					break;
				}
			}
		}
		return;
	}
	bool *scanned = (bool*)calloc(m->code->nfunctions, sizeof(bool));
	bool attached = true;
	while( attached ) {
		attached = false;
		for(i=0;i<m->code->nfunctions;i++) {
			int k;
			hl_function *f = m->code->functions + i;
			hl_function *real_f = f;
			if( scanned[i] ) continue;
			while( real_f && !real_f->obj ) real_f = real_f->field.ref;
			if( real_f == NULL ) continue;
			scanned[i] = true;
			for(k=0;k<f->nops;k++) {
				hl_opcode *op = f->ops + k;
				switch( op->op ) {
				case OCall0:
				case OCall1:
				case OCall2:
				case OCall3:
				case OCall4:
				case OCallN:
				case OStaticClosure:
				case OInstanceClosure:
					if( m->functions_indexes[op->p2] < m->code->nfunctions ) {
						hl_function *floc = m->code->functions + m->functions_indexes[op->p2];
						if( floc->obj || floc->field.ref ) continue;
						floc->field.ref = real_f;
						floc->ref = real_f->ref++;
						attached = true;
					}
					break;
				default:
					break;
				}
			}
		}
	}
	free(scanned);

	static hl_type_obj obj_entry = {0};
	hl_function *fent = m->code->functions + m->functions_indexes[m->code->entrypoint];
	obj_entry.name = USTR("");
	fent->obj = &obj_entry;
	fent->field.name = USTR("init");
}

#ifdef HL_VTUNE
#include <jitprofiling.h>
#define VTUNE_OFFSET(dbg,j)	((int)(dbg->large ? ((int*)dbg->offsets)[j] : ((unsigned short*)dbg->offsets)[j]))
h_bool hl_module_init_vtune( hl_module *m ) {
	int i;
	if( !iJIT_IsProfilingActive() || m->jit_debug == NULL )
		return false;
	for(i=0;i<m->code->nfunctions;i++) {
		hl_function *f = m->code->functions + i;
		void *faddr = m->functions_ptrs[f->findex];
		hl_debug_infos *dbg = m->jit_debug + i;

		iJIT_Method_Load jm = {0};
		char out[256];
		if( dbg->offsets == NULL ) continue;
		jm.method_id = iJIT_GetNewMethodID();
		if( f->obj ) {
			jm.class_file_name = hl_to_utf8(f->obj->name);
			jm.method_name = hl_to_utf8(f->field.name);
		} else if( f->field.ref ) {
			jm.class_file_name = hl_to_utf8(f->field.ref->obj->name);
			jm.method_name = hl_to_utf8(f->field.ref->field.name);
		} else {
			sprintf(out,"fun$%d", f->findex);
			jm.method_name = out;
		}
		jm.method_load_address = faddr;
		jm.method_size = VTUNE_OFFSET(dbg,f->nops);

		int j;
		int file = f->debug[0] & 0x7FFFFFFF;
		int curline = -1;
		LineNumberInfo *lines = (LineNumberInfo*)malloc(sizeof(LineNumberInfo)*f->nops);
		int nlines = 0;
		jm.source_file_name = m->code->debugfiles[file];
		for(j=0;j<f->nops;j++) {
			int file2 = f->debug[j<<1] & 0x7FFFFFFF;
			int line = f->debug[(j<<1)|1];
			if( file2 != file || line == curline ) continue;
			if( nlines ) lines[nlines-1].Offset = VTUNE_OFFSET(dbg,j);
			lines[nlines].LineNumber = line;
			curline = line;
			nlines++;
		}
		if( nlines ) lines[nlines-1].Offset = jm.method_size;
		if( nlines && jm.method_size ) {
			jm.line_number_table = lines;
			jm.line_number_size = nlines;
		}
		iJIT_NotifyEvent(iJVM_EVENT_TYPE_METHOD_LOAD_FINISHED,(void*)&jm);
		free(lines);
	}
	return true;
}
static void modules_init_vtune() {
	int i;
	for(i=0;i<modules_count;i++)
		hl_module_init_vtune(cur_modules[i]);
}
#endif

bool hl_module_init_natives( hl_module *m, bool strict ) {
	char tmp[256];
	int i;
	void *libHandler = NULL;
	const char *curlib = NULL;
	// a library is opened at most once per native
	m->libs = (void**)malloc(sizeof(void*)*m->code->nnatives);
	void **callbacks = strict ? (void**)malloc(sizeof(void*)*m->code->nnatives) : NULL;
	int ncallbacks = 0;
	if( strict && m->code->nnatives > 0 && (!m->libs || !callbacks) )
		goto failed;
	for(i=0;i<m->code->nnatives;i++) {
		hl_native *n = m->code->natives + i;
		const char *lib = n->lib;
		bool is_opt = *lib == '?';
		char *p, *end = tmp + sizeof(tmp) - 1;
		void *f;
		if( is_opt ) lib++;
		if( curlib != lib ) {
			curlib = lib;
			libHandler = resolve_library(m, lib, is_opt, strict);
		}
		if( libHandler == DISABLED_LIB_PTR ) {
			m->functions_ptrs[n->findex] = disabled_primitive;
			continue;
		}
		f = libHandler != MISSING_LIB_PTR && snprintf(tmp,sizeof(tmp),"hlp_%s",n->name) < (int)sizeof(tmp)
			? dlsym(libHandler,tmp) : NULL;
		if( f == NULL ) {
			if( is_opt ) {
				m->functions_ptrs[n->findex] = hl_prim_not_loaded;
				continue;
			}
			if( strict ) goto failed;
			hl_fatal2("Failed to load function %s@%s",n->lib,n->name);
		}
		const char *sign = NULL;
		m->functions_ptrs[n->findex] = ((void *(*)( const char **p ))f)(&sign);
		p = tmp;
		append_type(&p,end,n->t);
		*p = 0;
		if( sign ) {
			int slen = (int)strlen(sign);
			bool callback = slen && sign[slen-1] == *HL_CALLB;
			if( callback )
				slen--;
			// a signature that fills the buffer was cut
			if( p == end || slen != (int)strlen(tmp) || memcmp(sign,tmp,slen) != 0 ) {
				if( strict ) goto failed;
				hl_fatal4("Invalid signature for function %s@%s : %s required but %s found in hdll",n->lib,n->name,tmp,sign);
			}
			if( callback ) {
				if( strict )
					callbacks[ncallbacks++] = m->functions_ptrs[n->findex];
				else
					hl_jit_tag_callback(m->functions_ptrs[n->findex]);
			}
		}
	}
	for(i=0;i<ncallbacks;i++)
		hl_jit_tag_callback(callbacks[i]);
	free(callbacks);
	return true;
failed:
	free(callbacks);
	return false;
}

void hl_module_init_constant( hl_module *m, hl_constant *c ) {
	hl_type *t = m->code->globals[c->global];
	hl_runtime_obj *rt;
	vdynamic **global = (vdynamic**)(m->globals_data + m->globals_indexes[c->global]);
	vdynamic *v = NULL;
	switch (t->kind) {
	case HOBJ:
	case HSTRUCT:
		rt = hl_get_obj_rt(t);
		v = (vdynamic*)hl_malloc(&m->ctx.alloc,rt->size);
		v->t = t;
		for(int i=0;i<c->nfields;i++) {
			int idx = c->fields[i];
			hl_type *ft = t->obj->fields[i].t;
			void *addr = (char*)v + rt->fields_indexes[i];
			switch (ft->kind) {
			case HI32:
				*(int*)addr = m->code->ints[idx];
				break;
			case HBOOL:
				*(bool*)addr = idx != 0;
				break;
			case HF64:
				*(double*)addr = m->code->floats[idx];
				break;
			case HBYTES:
				*(const void**)addr = hl_get_ustring(m->code, idx);
				break;
			case HTYPE:
				*(hl_type**)addr = m->code->types[idx];
				break;
			default:
				*(void**)addr = *(void**)(m->globals_data + m->globals_indexes[idx]);
				break;
			}
		}
		break;
	default:
		hl_fatal("assert");
	}
	*global = v;
	hl_remove_root(global);
}

void hl_module_add( hl_module *m ) {
	hl_debug_lock(true);
	hl_module **old_modules = cur_modules;
	hl_module **new_modules = (hl_module**)malloc(sizeof(void*)*(modules_count + 1));
	memcpy(new_modules, old_modules, sizeof(void*)*modules_count);
	new_modules[modules_count] = m;
	cur_modules = new_modules;
	modules_count++;
	free(old_modules);
	hl_debug_module_added(m);
	hl_debug_lock(false);
	hl_debug_module_break();
}

int hl_module_init( hl_module *m, int flags ) {
	int i;
	jit_ctx *ctx;
	bool hot_reload = (flags & HL_MODULE_HOT_RELOAD) != 0;
	bool legacy_reload = hot_reload && m->code->version < 7;
	if( hot_reload && !legacy_reload )
		hl_hot_reload_prepare(m);
	// expand globals
	if( legacy_reload ) {
		int nsize = m->globals_size + HOT_RELOAD_EXTRA_GLOBALS * sizeof(void*);
		int *nindexes = malloc(sizeof(int) * (m->code->nglobals + HOT_RELOAD_EXTRA_GLOBALS));
		memcpy(nindexes,m->globals_indexes,sizeof(int)*m->code->nglobals);
		memset(nindexes + m->code->nglobals,0xFF,HOT_RELOAD_EXTRA_GLOBALS * sizeof(int));
		free(m->globals_indexes);
		free(m->globals_data);
		m->globals_indexes = nindexes;
		m->globals_max = m->code->nglobals + HOT_RELOAD_EXTRA_GLOBALS;
		m->globals_max_size = nsize;
		m->globals_data = malloc(nsize);
		memset(m->globals_data,0,m->globals_size);
		memset(m->globals_data + m->globals_size,0xFF,HOT_RELOAD_EXTRA_GLOBALS * sizeof(void*));
	}
	// RESET globals
	for(i=0;i<m->code->nglobals;i++) {
		hl_type *t = m->code->globals[i];
		if( t->kind == HFUN ) *(void**)(m->globals_data + m->globals_indexes[i]) = hl_module_null_function;
		if( hl_is_ptr(t) )
			hl_add_root(m->globals_data+m->globals_indexes[i]);
	}
	// inits
	if( hot_reload ) m->hash = legacy_reload ? hl_legacy_code_hash_alloc(m->code) : hl_code_hash_alloc(m->code);
	hl_module_init_natives(m,false);
	hl_module_init_indexes(m);
#	ifdef WIN64_UNWIND_TABLES
	m->unwind_table_size = m->code->nfunctions + 10; // extra space for jit internals
	m->unwind_table = malloc(sizeof(RUNTIME_FUNCTION) * m->unwind_table_size);
	memset(m->unwind_table, 0, sizeof(RUNTIME_FUNCTION) * m->unwind_table_size);
#	endif
	// JIT
	ctx = hl_jit_alloc();
	if( ctx == NULL )
		return 0;
	bool dump = (flags & HL_MODULE_DUMP) != 0;
	m->debug = (flags & HL_MODULE_DEBUG) != 0;
	hl_jit_init(ctx, m);
	for(i=0;i<m->code->nfunctions;i++) {
		hl_function *f = m->code->functions + i;
		int fpos = hl_jit_function(ctx, m, f);
		if( fpos < 0 ) {
			hl_jit_free(ctx, false);
			return 0;
		}
		m->functions_ptrs[f->findex] = (void*)(int_val)fpos;
		if( dump ) hl_emit_dump(ctx);
	}
	m->jit_code = hl_jit_code(ctx, m, &m->codesize, &m->jit_debug, NULL);
	if( m->jit_code == NULL ) {
		hl_jit_free(ctx, false);
		return 0;
	}
	for(i=0;i<m->code->nfunctions;i++) {
		hl_function *f = m->code->functions + i;
		m->functions_ptrs[f->findex] = ((unsigned char*)m->jit_code) + ((int_val)m->functions_ptrs[f->findex]);
	}
	// INIT constants
	for(i=0;i<m->code->nconstants;i++) {
		hl_constant *c = m->code->constants + i;
		hl_module_init_constant(m, c);
	}
	hl_module_add(m);
	hl_setup.resolve_symbol = module_resolve_symbol;
	hl_setup.capture_stack = hl_module_capture_stack;
	hl_setup.capture_break_context = module_capture_break_context;
	hl_gc_set_dump_types(hl_module_types_dump);
#	ifdef HL_VTUNE
	hl_setup.vtune_init = modules_init_vtune;
#	endif
#	ifdef WIN64_UNWIND_TABLES
	RtlAddFunctionTable(m->unwind_table, m->unwind_table_size, (DWORD64)m->jit_code);
#	endif
	if( legacy_reload ) {
		m->jit_ctx = ctx;
		hl_legacy_code_hash_finalize(m->hash);
	} else {
		hl_jit_free(ctx, false);
		if( hot_reload ) hl_hot_reload_init(m);
	}
	return 1;
}

bool hl_module_same_type( hl_type *t1, hl_type *t2 ) {
	if( hl_safe_cast(t1,t2) )
		return true;
	if( t1->kind != t2->kind )
		return false;
	int i;
	switch( t1->kind ) {
	case HOBJ:
	case HSTRUCT:
		return ucmp(t1->obj->name,t2->obj->name) == 0;
	case HFUN:
	case HMETHOD:
		if( t1->fun->nargs != t2->fun->nargs )
			return false;
		for(i=0;i<t1->fun->nargs;i++)
			if( !hl_module_same_type(t1->fun->args[i],t2->fun->args[i]) )
				return false;
		return hl_module_same_type(t1->fun->ret, t2->fun->ret);
	case HVIRTUAL:
		if( t1->virt == t2->virt )
			return true;
		if( t1->virt->nfields != t2->virt->nfields )
			return false;
		hl_type_virtual *vt2 = t2->virt;
		t2->virt = t1->virt; // assume equals !
		for(i=0;i<t1->virt->nfields;i++) {
			hl_obj_field *f1 = t1->virt->fields + i;
			hl_obj_field *f2 = t2->virt->fields + i;
			if( f1->hashed_name != f2->hashed_name || !hl_module_same_type(f1->t, f2->t) ) {
				t2->virt = vt2;
				return false;
			}
		}
		t2->virt = vt2;
		return true;
	case HABSTRACT:
		return ucmp(t1->abs_name, t2->abs_name) == 0;
	case HENUM:
		return ucmp(t1->tenum->name, t2->tenum->name) == 0;
	case HPACKED:
		return hl_module_same_type(t1->tparam, t2->tparam);
	default:
		break;
	}
	return false;
}

static int check_same_obj( hl_type_obj *o1, hl_type_obj *o2 ) {
	if( o1->nproto != o2->nproto || o1->nfields != o2->nfields || o1->nbindings != o2->nbindings )
		return -1;
	int i;
	for(i=0;i<o1->nproto;i++)
		if( o1->proto[i].hashed_name != o2->proto[i].hashed_name )
			return -1;
	for(i=0;i<o1->nfields;i++)
		if( o1->fields[i].hashed_name != o2->fields[i].hashed_name || !hl_module_same_type(o1->fields[i].t,o2->fields[i].t) )
			return -1;
	for(i=0;i<o1->nproto;i++)
		if( o1->proto[i].pindex != o2->proto[i].pindex )
			return -2;
	return 0;
}

hl_type *hl_module_resolve_type( hl_module *m, hl_type *t, bool err ) {
	int i;
	if( t->kind != HOBJ && t->kind != HSTRUCT )
		return NULL;
	for(i=0;i<m->code->ntypes;i++) {
		hl_type *t2 = m->code->types[i];
		if( t2->kind == t->kind && ucmp(t->obj->name,t2->obj->name) == 0 ) {
			int r = check_same_obj(t->obj,t2->obj);
			if( r == 0 )
				return t2;
			if( err ) {
				if( r == -2 )
					hl_error("Class '%s' has different prototype than loader (missing @:virtual)",t->obj->name);
				else
					hl_error("Class '%s' has different definition than loader",t->obj->name);
			}
			return NULL;
		}
	}
	return NULL;
}

static const uchar *reload_type_name( hl_type *t ) {
	switch( t->kind ) {
	case HOBJ:
	case HSTRUCT:
		return t->obj->name;
	case HENUM:
		// Closure tuples have no type global, even if their name index decodes to a string.
		return t->tenum->global_value && t->tenum->name[0] ? t->tenum->name : NULL;
	default:
		return NULL;
	}
}

typedef struct {
	hl_type *live;
	hl_type *candidate;
} reload_type_pair;

typedef struct {
	reload_type_pair *pairs;
	reload_type_pair *pending;
	size_t count;
	size_t capacity;
	size_t pending_count;
} reload_type_memo;

static reload_type_pair *reload_pair_slot( reload_type_pair *pairs, size_t capacity, hl_type *a, hl_type *b ) {
	size_t first = (size_t)(uintptr_t)a >> 3;
	size_t second = (size_t)(uintptr_t)b >> 3;
	size_t slot = (first ^ (second + (size_t)0x9E3779B9u + (first << 6) + (first >> 2))) & (capacity - 1);
	while( pairs[slot].live && (pairs[slot].live != a || pairs[slot].candidate != b) )
		slot = (slot + 1) & (capacity - 1);
	return pairs + slot;
}

static bool reload_queue_type( hl_type *a, hl_type *b, reload_type_memo *memo ) {
	if( a == b )
		return true;
	if( a == NULL || b == NULL || a->kind != b->kind )
		return false;
	if( memo->count == memo->capacity / 2 ) {
		size_t capacity = memo->capacity ? memo->capacity * 2 : 64;
		if( capacity < memo->capacity || capacity > (size_t)-1 / sizeof(reload_type_pair) )
			return false;
		reload_type_pair *pairs = (reload_type_pair*)calloc(capacity,sizeof(reload_type_pair));
		if( !pairs )
			return false;
		reload_type_pair *pending = (reload_type_pair*)realloc(memo->pending,capacity / 2 * sizeof(reload_type_pair));
		if( !pending ) {
			free(pairs);
			return false;
		}
		for(size_t i=0;i<memo->capacity;i++) {
			reload_type_pair pair = memo->pairs[i];
			if( pair.live )
				*reload_pair_slot(pairs,capacity,pair.live,pair.candidate) = pair;
		}
		free(memo->pairs);
		memo->pairs = pairs;
		memo->pending = pending;
		memo->capacity = capacity;
	}
	reload_type_pair *slot = reload_pair_slot(memo->pairs,memo->capacity,a,b);
	// Record a pair when queued so shared and cyclic references are visited once.
	if( !slot->live ) {
		reload_type_pair pair = { a, b };
		*slot = pair;
		memo->pending[memo->pending_count++] = pair;
		memo->count++;
	}
	return true;
}

static bool reload_same_enum( hl_type_enum *a, hl_type_enum *b, reload_type_memo *memo ) {
	if( a->nconstructs != b->nconstructs )
		return false;
	for(int i=0;i<a->nconstructs;i++) {
		hl_enum_construct *c1 = a->constructs + i, *c2 = b->constructs + i;
		if( c1->nparams != c2->nparams || ucmp(c1->name,c2->name) != 0 )
			return false;
		for(int j=0;j<c1->nparams;j++)
			if( !reload_queue_type(c1->params[j],c2->params[j],memo) )
				return false;
	}
	return true;
}

static bool reload_check_type( hl_type *a, hl_type *b, reload_type_memo *memo ) {
	switch( a->kind ) {
	case HOBJ:
	case HSTRUCT:
		// Named types are compared separately in reload_same_layouts.
		return ucmp(a->obj->name,b->obj->name) == 0;
	case HENUM: {
		const uchar *name_a = reload_type_name(a), *name_b = reload_type_name(b);
		if( name_a || name_b )
			return name_a && name_b && ucmp(name_a,name_b) == 0;
		return reload_same_enum(a->tenum,b->tenum,memo);
	}
	case HABSTRACT:
		return ucmp(a->abs_name,b->abs_name) == 0;
	case HREF:
	case HNULL:
	case HPACKED:
		return reload_queue_type(a->tparam,b->tparam,memo);
	case HFUN:
	case HMETHOD:
		if( a->fun->nargs != b->fun->nargs )
			return false;
		for(int i=0;i<a->fun->nargs;i++)
			if( !reload_queue_type(a->fun->args[i],b->fun->args[i],memo) )
				return false;
		return reload_queue_type(a->fun->ret,b->fun->ret,memo);
	case HVIRTUAL:
		if( a->virt->nfields != b->virt->nfields )
			return false;
		for(int i=0;i<a->virt->nfields;i++) {
			hl_obj_field *f1 = a->virt->fields + i, *f2 = b->virt->fields + i;
			if( ucmp(f1->name,f2->name) != 0 || !reload_queue_type(f1->t,f2->t,memo) )
				return false;
		}
		return true;
	default:
		return true;
	}
}

static bool reload_check_types( reload_type_memo *memo ) {
	while( memo->pending_count > 0 ) {
		reload_type_pair pair = memo->pending[--memo->pending_count];
		if( !reload_check_type(pair.live,pair.candidate,memo) )
			return false;
	}
	return true;
}

static hl_type *reload_function_type( hl_code_hash *hash, int findex ) {
	hl_code *c = hash->code;
	int index = hash->functions_indexes[findex];
	return index < c->nfunctions ? c->functions[index].type : c->natives[index - c->nfunctions].t;
}

static bool reload_same_layout( hl_code_hash *live, hl_type *a, hl_code_hash *candidate, hl_type *b, reload_type_memo *memo ) {
	// Layouts must also pass the patcher's hash-based type aliasing check.
	if( hl_legacy_code_hash_type(live,a) != hl_legacy_code_hash_type(candidate,b) )
		return false;
	if( a->kind == HENUM )
		return reload_same_enum(a->tenum,b->tenum,memo);
	hl_type_obj *o1 = a->obj, *o2 = b->obj;
	if( !reload_queue_type(o1->super,o2->super,memo) )
		return false;
	if( o1->nfields != o2->nfields || o1->nproto != o2->nproto || o1->nbindings != o2->nbindings )
		return false;
	for(int i=0;i<o1->nfields;i++) {
		hl_obj_field *f1 = o1->fields + i, *f2 = o2->fields + i;
		if( ucmp(f1->name,f2->name) != 0 || !reload_queue_type(f1->t,f2->t,memo) )
			return false;
	}
	for(int i=0;i<o1->nproto;i++) {
		hl_obj_proto *p1 = o1->proto + i, *p2 = o2->proto + i;
		if( p1->pindex != p2->pindex || ucmp(p1->name,p2->name) != 0 ||
			!reload_queue_type(reload_function_type(live,p1->findex),reload_function_type(candidate,p2->findex),memo) )
			return false;
	}
	for(int i=0;i<o1->nbindings;i++) {
		int *b1 = o1->bindings + i*2, *b2 = o2->bindings + i*2;
		if( b1[0] != b2[0] ||
			!reload_queue_type(reload_function_type(live,b1[1]),reload_function_type(candidate,b2[1]),memo) )
			return false;
	}
	return true;
}

static bool reload_same_layouts( hl_code_hash *live, hl_code_hash *candidate ) {
	hl_code *c1 = live->code, *c2 = candidate->code;
	reload_type_memo memo = { 0 };
	bool *matched = (bool*)calloc(c1->ntypes,sizeof(bool));
	if( !matched )
		return false;
	bool same = false;
	int named = 0;
	for(int i=0;i<c1->ntypes;i++)
		if( reload_type_name(c1->types[i]) )
			named++;
	for(int i=0;i<c2->ntypes;i++) {
		hl_type *t2 = c2->types[i];
		const uchar *name = reload_type_name(t2);
		if( !name )
			continue;
		int j;
		for(j=0;j<c1->ntypes;j++) {
			hl_type *t1 = c1->types[j];
			if( t1->kind != t2->kind )
				continue;
			const uchar *live_name = reload_type_name(t1);
			if( live_name && ucmp(live_name,name) == 0 )
				break;
		}
		if( j == c1->ntypes || matched[j] || !reload_same_layout(live,c1->types[j],candidate,t2,&memo) )
			goto done;
		matched[j] = true;
		named--;
	}
	same = named == 0 && reload_check_types(&memo);
done:
	free(matched);
	free(memo.pairs);
	free(memo.pending);
	return same;
}

// The module keeps c only after applying the patch, including when the entry point throws.
hl_reload_result hl_module_patch_legacy( hl_module *m1, hl_code *c, bool strict ) {
	if( strict && (m1->reload_layout_changed || m1->reload_added_functions) )
		return HL_RELOAD_RESTART_REQUIRED;
	hl_code_hash *hash = hl_legacy_code_hash_alloc(c);
	bool same_layouts = !m1->reload_layout_changed && reload_same_layouts(m1->hash,hash);
	if( strict && !same_layouts ) {
		hl_legacy_code_hash_free(hash);
		return HL_RELOAD_RESTART_REQUIRED;
	}
	int i,i1,i2;
	bool has_changes = false;
	bool added_functions = false;
	int changes_count = 0;
	hl_reload_result result = HL_RELOAD_RESTART_REQUIRED;
	jit_ctx *ctx = m1->jit_ctx;
	// restored if the patch is refused
	int *old_hashes = (int*)malloc(sizeof(int) * m1->code->nfunctions);
	memcpy(old_hashes, m1->hash->functions_hashes, sizeof(int) * m1->code->nfunctions);

	hl_module *m2 = hl_module_alloc(c);
	m2->hash = hash;
	hl_legacy_code_hash_remap_globals(m2->hash,m1->hash);

	// share global data : the new globals are stored after the ones of m1 and of the previous patches,
	// in the space reserved by hl_module_init
	free(m2->globals_data);
	free(m2->globals_indexes);
	m2->globals_data = NULL;
	m2->globals_indexes = NULL;
	int gsize = m1->globals_size;
	for(i=m1->code->nglobals;i<m2->code->nglobals;i++) {
		hl_type *t = c->globals[i];
		gsize += hl_pad_size(gsize, t);
		gsize += hl_type_size(t);
	}
	if( m2->code->nglobals > m1->globals_max || gsize > m1->globals_max_size ) {
		printf("[HotReload] Too many new globals\n");
		fflush(stdout);
		free(old_hashes);
		hl_module_free(m2);
		return HL_RELOAD_RESTART_REQUIRED;
	}
	if( strict && !hl_module_init_natives(m2,true) ) {
		free(old_hashes);
		hl_module_free(m2);
		return HL_RELOAD_ERROR;
	}
	m2->globals_data = m1->globals_data;
	m2->globals_indexes = m1->globals_indexes;
	gsize = m1->globals_size;
	for(i=m1->code->nglobals;i<m2->code->nglobals;i++) {
		hl_type *t = c->globals[i];
		gsize += hl_pad_size(gsize, t);
		m2->globals_indexes[i] = gsize;
		gsize += hl_type_size(t);
		if( hl_is_ptr(t) )
			hl_add_root(m2->globals_data+m2->globals_indexes[i]);
	}
	memset(m2->globals_data+m1->globals_size,0,gsize - m1->globals_size);
	m2->globals_size = gsize;

	if( !strict ) hl_module_init_natives(m2,false);
	hl_module_init_indexes(m2);
	m2->debug = m1->debug;
#	ifdef WIN64_UNWIND_TABLES
	m2->unwind_table_size = m2->code->nfunctions + 10; // extra space for jit internals
	m2->unwind_table = malloc(sizeof(RUNTIME_FUNCTION) * m2->unwind_table_size);
	memset(m2->unwind_table, 0, sizeof(RUNTIME_FUNCTION) * m2->unwind_table_size);
#	endif
	hl_jit_reset(ctx, m2);
	hl_legacy_code_hash_finalize(m2->hash);

	for(i=0;i<m2->code->nconstants;i++) {
		hl_constant *c = m2->code->constants + i;
		if( c->global >= m1->code->nglobals )
			hl_module_init_constant(m2, c);
	}

	for(i2=0;i2<m2->code->nfunctions;i2++) {
		hl_function *f2 = m2->code->functions + i2;
		int sign2 = m2->hash->functions_signs[i2];
		if( f2->field.name == NULL ) {
			m2->hash->functions_hashes[i2] = -1;
			continue;
		}
		for(i1=0;i1<m1->code->nfunctions;i1++) {
			int sign1 = m1->hash->functions_signs[i1];
			if( sign1 == sign2 ) {
				hl_function *f1 = m1->code->functions + i1;
				if( (f1->obj != NULL) != (f2->obj != NULL) || !f1->field.name || !f2->field.name ) {
					printf("[HotReload] Signature conflict\n");
					continue;
				}
				if( ucmp(fun_obj(f1)->name,fun_obj(f2)->name) != 0 || ucmp(fun_field_name(f1),fun_field_name(f2)) != 0 ) {
					printf("[HotReload] Signature conflict\n");
					continue;
				}

				int hash2 = m2->hash->functions_hashes[i2];
				int hash1 = m1->hash->functions_hashes[i1];
				m2->hash->functions_hashes[i2] = i1; // index reference
				if( hash1 == hash2 )
					break;
#				ifdef HL_DEBUG
				uprintf(USTR("%s."), fun_obj(f1)->name);
				uprintf(USTR("%s"), fun_field_name(f1));
				if( !f1->obj )
					printf("~%d", f1->ref);
				printf(" has been modified [%d]\n", f1->nops);
#				endif
				changes_count++;

				m1->hash->functions_hashes[i1] = hash2; // update hash
				int fpos = hl_jit_function(ctx, m2, f2);
				if( fpos < 0 ) goto failed;
				m2->functions_ptrs[f2->findex] = (void*)(int_val)fpos;
				has_changes = true;
				break;
			}
		}
		if( i1 == m1->code->nfunctions ) {
			// not found (signature changed or new method) : inject new method!
			int fpos = hl_jit_function(ctx, m2, f2);
			if( fpos < 0 ) goto failed;
			m2->hash->functions_hashes[i2] = -1;
			m2->functions_ptrs[f2->findex] = (void*)(int_val)fpos;
#			ifdef HL_DEBUG
			uprintf(USTR("%s."), fun_obj(f2)->name);
			uprintf(USTR("%s"), fun_field_name(f2));
			if( !f2->obj )
				printf("~%d", f2->ref);
			printf(" has been added\n");
#			endif
			changes_count++;
			has_changes = true;
			added_functions = true;
		}
	}
	if( !has_changes ) {
		printf("[HotReload] No changes found\n");
		fflush(stdout);
		result = HL_RELOAD_UNCHANGED;
		goto failed;
	}

	// patch same types
	for(i1=0;i1<m1->code->ntypes;i1++) {
		hl_type *p = m1->code->types[i1];
		switch( p->kind ) {
		case HOBJ:
		case HSTRUCT:
			break;
		case HENUM:
			if( !p->tenum->global_value ) continue;
			break;
		default:
			continue;
		}
		for(i2=0;i2<c->ntypes;i2++) {
			hl_type *t = c->types[i2];
			if( p->kind != t->kind ) continue;
			switch( p->kind ) {
			case HOBJ:
			case HSTRUCT:
				if( ucmp(p->obj->name,t->obj->name) != 0 ) continue;
				if( hl_legacy_code_hash_type(m1->hash,p) == hl_legacy_code_hash_type(m2->hash,t)  ) {
					t->obj = p->obj; // alias the types ! they are different pointers but have the same layout
					if( p->vobj_table ) {
						void **table = hl_vobj_proto(t);
						memcpy(table, p->vobj_table, p->obj->rt->nproto * sizeof(void*));
						t->vobj_table = table;
					}
				} else {
					uprintf(USTR("[HotReload] Type %s has changed\n"),t->obj->name);
					changes_count++;
				}
				break;
			case HENUM:
				if( ucmp(p->tenum->name,t->tenum->name) != 0 ) continue;
				if( hl_legacy_code_hash_type(m1->hash,p) == hl_legacy_code_hash_type(m2->hash,t)  ) {
					t->tenum = p->tenum; // alias the types ! they are different pointers but have the same layout
				} else {
					uprintf(USTR("[HotReload] Type %s has changed\n"),t->tenum->name);
					changes_count++;
				}
				break;
			default:
				break;
			}
			break;
		}
	}

	m2->jit_code = hl_jit_code(ctx, m2, &m2->codesize, &m2->jit_debug, m1);

	// patch missing debug info
	int start = -1;
	if( m2->jit_debug ) {
		for(i=0;i<c->nfunctions;i++) {
			if( m2->jit_debug[i].start < 0 ) {
				m2->jit_debug[i].start = start;
				m2->jit_debug[i].offsets = NULL;
			} else {
				start = m2->jit_debug[i].start;
			}
		}
	}

	hl_jit_free(ctx,true);

	if( m2->jit_code == NULL ) {
		printf("[HotReload] Couldn't JIT result\n");
		fflush(stdout);
		goto failed;
	}
#	ifdef WIN64_UNWIND_TABLES
	RtlAddFunctionTable(m2->unwind_table, m2->unwind_table_size, (DWORD64)m2->jit_code);
#	endif

	for(i=0;i<m2->code->nfunctions;i++) {
		hl_function *f2 = m2->code->functions + i;
		if( m2->hash->functions_hashes[i] < -1 ) continue;
		if( m2->functions_ptrs[f2->findex] == NULL ) continue;
		void *ptr = ((unsigned char*)m2->jit_code) + ((int_val)m2->functions_ptrs[f2->findex]);
		m2->functions_ptrs[f2->findex] = ptr;
		// update real function ptr
		if( m2->hash->functions_hashes[i] < 0 ) continue;
		hl_function *f1 = m1->code->functions + m2->hash->functions_hashes[i];
		hl_jit_patch_method(m1->functions_ptrs[f1->findex], m1->functions_ptrs + f1->findex);
		m1->functions_ptrs[f1->findex] = ptr;
	}
	for(i=0;i<m1->code->ntypes;i++) {
		hl_type *t = m1->code->types[i];
		if( t->kind == HOBJ || t->kind == HSTRUCT ) hl_flush_proto(t);
	}

	if( changes_count > 0 ) {
		printf("[HotReload] %d changes\n", changes_count);
		fflush(stdout);
	}
	hl_module_add(m2);
	m1->reload_layout_changed = !same_layouts;
	m1->reload_added_functions |= added_functions;

	// the globals that were added now belong to m1 : the next patch finds them by signature and adds its own after them
	free(m1->hash->globals_signs);
	m1->hash->globals_signs = (int*)malloc(sizeof(int) * c->nglobals);
	memcpy(m1->hash->globals_signs, m2->hash->globals_signs, sizeof(int) * c->nglobals);
	m1->code->globals = c->globals;
	m1->code->nglobals = c->nglobals;
	m1->globals_size = m2->globals_size;

	// call entry point (will only update types)
	// it allocates the core types again : keep the values the globals already had, the running code might hold them
	unsigned char *old_globals = (unsigned char*)hl_gc_alloc_raw(m1->globals_size);
	memcpy(old_globals, m1->globals_data, m1->globals_size);
	bool isExc = false;
	vdynamic *exc = NULL;
	for(i=modules_count-1;i>=0;i--) {
		hl_module *m = cur_modules[i];
		// only m1 and its patches, which share its globals : a plugin has its own and its entry point should not run again
		if( m->globals_data == m1->globals_data && m->functions_ptrs[m->code->entrypoint] ) {
			vclosure cl;
			cl.t = m->code->functions[m->functions_indexes[m->code->entrypoint]].type;
			cl.fun = m->functions_ptrs[m->code->entrypoint];
			cl.hasValue = 0;
			exc = hl_dyn_call_safe(&cl,NULL,0,&isExc);
			break;
		}
	}
	for(i=0;i<m1->code->nglobals;i++) {
		void *old = *(void**)(old_globals + m1->globals_indexes[i]);
		if( hl_is_ptr(m1->code->globals[i]) && old )
			*(void**)(m1->globals_data + m1->globals_indexes[i]) = old;
	}

	free(old_hashes);
	// the patch is applied whatever the entry point did : its exception is thrown again, for the caller to report
	if( isExc ) hl_rethrow(exc);
	return HL_RELOAD_APPLIED;

failed:
	hl_jit_free(ctx,true);
	memcpy(m1->hash->functions_hashes, old_hashes, sizeof(int) * m1->code->nfunctions);
	free(old_hashes);
	// the globals are shared with m1 : only release the ones that were added
	for(i=m1->code->nglobals;i<m2->code->nglobals;i++)
		if( hl_is_ptr(m2->code->globals[i]) )
			hl_remove_root(m2->globals_data+m2->globals_indexes[i]);
	memset(m2->globals_data+m1->globals_size,0,m2->globals_size - m1->globals_size);
	m2->globals_data = NULL;
	m2->globals_indexes = NULL;
	hl_module_free(m2);
	return result;
}

void hl_module_free( hl_module *m ) {
	if( m->globals_data && m->globals_indexes ) {
		for(int i=0;i<m->code->nglobals;i++) {
			if( hl_is_ptr(m->code->globals[i]) )
				hl_remove_root(m->globals_data+m->globals_indexes[i]);
		}
	}
	hl_free(&m->ctx.alloc);
	hl_free_executable_memory(m->jit_code, m->codesize); // fix: was m->code — munmap'd the wrong pointer, leaking the JIT region
#ifdef WIN64_UNWIND_TABLES
	RtlDeleteFunctionTable(m->unwind_table);
	free(m->unwind_table);
#endif
	if( m->hash ) {
		if( m->code->version < 7 ) hl_legacy_code_hash_free(m->hash); else hl_code_hash_free(m->hash);
	}
	if( m->hot ) hl_hot_reload_free(m->hot);
	free(m->functions_extern);
	free(m->globals_remap);
	free(m->functions_indexes);
	free(m->functions_ptrs);
	free(m->ctx.functions_types);
	free(m->globals_indexes);
	free(m->globals_data);
	if( m->jit_debug ) {
		int i;
		for(i=0;i<m->code->nfunctions;i++) {
			free(m->jit_debug[i].offsets);
			free(m->jit_debug[i].vars);
		}
		free(m->jit_debug);
	}
	if( m->jit_ctx )
		hl_jit_free(m->jit_ctx,false);
	for(int i=0;i<m->nlibs;i++)
		dlclose(m->libs[i]);
	free(m->libs);
	free(m);
}

// Unlink m from the global cur_modules registry before freeing it. hl_module_free
// alone leaves a dangling pointer in cur_modules, so the next stack walk / exception
// resolution dereferences freed memory (deterministic SIGSEGV).
void hl_module_remove( hl_module *m ) {
	int i, j;
	hl_debug_lock(true);
	for(i=0;i<modules_count;i++) {
		if( cur_modules[i] == m ) {
			for(j=i;j<modules_count-1;j++)
				cur_modules[j] = cur_modules[j+1];
			modules_count--;
			break;
		}
	}
	hl_debug_lock(false);
	hl_module_free(m);
}
