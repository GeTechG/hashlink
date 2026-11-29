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
#include <jit.h>
#include "hlsystem.h"

#ifdef HL_WIN
#	include <locale.h>
typedef uchar pchar;
#define pprintf(str,file)	uprintf(USTR(str),file)
#define pfopen(file,ext) _wfopen(file,USTR(ext))
#define pcompare wcscmp
#define ptoi(s)	wcstol(s,NULL,10)
#define PSTR(x) USTR(x)
#else
#	include <sys/stat.h>
typedef char pchar;
#define pprintf printf
#define pfopen fopen
#define pcompare strcmp
#define ptoi atoi
#define PSTR(x) x
#endif

#if defined(HL_WIN_DESKTOP) && defined(HL_DX12_AGILITY_VERSION)
__declspec(dllexport) extern const UINT D3D12SDKVersion = HL_DX12_AGILITY_VERSION;
__declspec(dllexport) extern const char* D3D12SDKPath = u8"./D3D12/";
#endif

typedef struct {
	unsigned char *bytes;
	int size;
} code_file;

typedef struct {
	pchar *file;
	hl_code *code;
	hl_module *m;
	vdynamic *ret;
	int file_time;
	bool reloading;
	code_file last_reload; // the last file stays available through process shutdown
} main_context;

// 0 if the file cannot be read
static int pfiletime( pchar *file )	{
#ifdef HL_WIN
	struct _stat32 st;
	if( _wstat32(file,&st) != 0 ) return 0;
	return (int)st.st_mtime;
#else
	struct stat st;
	if( stat(file,&st) != 0 ) return 0;
	return (int)st.st_mtime;
#endif
}

static code_file read_code_file( const pchar *file, bool print_errors ) {
	code_file data = { 0 };
	FILE *f = pfopen(file,"rb");
	if( f == NULL ) {
		if( print_errors ) pprintf("File not found '%s'\n",file);
		return data;
	}
	fseek(f, 0, SEEK_END);
	data.size = (int)ftell(f);
	fseek(f, 0, SEEK_SET);
	data.bytes = data.size < 0 ? NULL : (unsigned char*)malloc(data.size);
	int pos = 0;
	while( data.bytes && pos < data.size ) {
		int r = (int)fread(data.bytes + pos, 1, data.size-pos, f);
		if( r <= 0 ) break;
		pos += r;
	}
	fclose(f);
	if( data.bytes == NULL || pos < data.size ) {
		free(data.bytes);
		data.bytes = NULL;
		if( print_errors ) pprintf("Failed to read '%s'\n",file);
	}
	return data;
}

static hl_code *load_code( const pchar *file, char **error_msg, bool print_errors, bool keep_data ) {
	code_file data = read_code_file(file,print_errors);
	if( data.bytes == NULL )
		return NULL;
	hl_code *code = hl_code_read(data.bytes,data.size,error_msg);
	if( code && keep_data ) {
		code->raw_data = data.bytes;
		code->raw_size = data.size;
	} else
		free(data.bytes);
	return code;
}

static main_context* main_ctx = NULL;

static void remember_reload( main_context *m, code_file data ) {
	free(m->last_reload.bytes);
	m->last_reload = data;
}

static bool check_reload_bytecode7( vbyte *alt_file ) {
	main_context* m = main_ctx;
	pchar* file = alt_file ? (pchar*)alt_file : m->file;
	bool changed;
	if( !hl_hot_reload_file_changed(file) )
		return false;
	char *error_msg = NULL;
	hl_code *code = load_code(file, &error_msg, false, hl_setup.is_debugger_enabled);
	if( code == NULL )
		return false;
	if( code->version != m->code->version ) {
		free(code->raw_data);
		hl_code_free(code);
		hl_free(&code->alloc);
		return false;
	}
	changed = hl_module_patch(m->m, code);
	if( !changed ) {
		free(code->raw_data);
		code->raw_data = NULL;
	}
	hl_hot_reload_file_loaded(code);
	hl_code_free(code);
	if( !changed ) hl_free(&code->alloc);
	return changed;
}

static void finish_reload( main_context *m ) {
	hl_global_lock(true);
	m->reloading = false;
	hl_global_lock(false);
}

static hl_reload_result reload_candidate( vbyte *alt_file, bool strict ) {
	main_context* m = main_ctx;
	pchar* file = alt_file ? (pchar*)alt_file : m->file;
	int time = strict ? m->file_time : pfiletime(file);
	if( !strict && time == m->file_time )
		return HL_RELOAD_UNCHANGED;
	code_file data = read_code_file(file,false);
	if( data.bytes == NULL )
		return HL_RELOAD_ERROR;
	if( strict && !m->m->reload_layout_changed && m->last_reload.bytes && data.size == m->last_reload.size &&
		memcmp(data.bytes,m->last_reload.bytes,data.size) == 0 ) {
		free(data.bytes);
		return HL_RELOAD_UNCHANGED;
	}
	char *error_msg = NULL;
	hl_code *code = hl_code_read(data.bytes,data.size,&error_msg);
	if( !strict || code == NULL ) {
		free(data.bytes);
		data.bytes = NULL;
	}
	if( code == NULL )
		return HL_RELOAD_ERROR;
	if( code->version >= 7 ) {
		hl_code_free(code);
		hl_free(&code->alloc);
		free(data.bytes);
		return HL_RELOAD_RESTART_REQUIRED;
	}
	// If the entry point throws, the patch is already applied and owns the code.
	hl_trap_ctx trap;
	vdynamic *exc;
	hl_trap(trap, exc, on_exception);
	hl_reload_result result = hl_module_patch_legacy(m->m, code, strict);
	hl_endtrap(trap);
	if( !strict ) m->file_time = time;
	hl_code_free(code);
	if( result == HL_RELOAD_APPLIED ) {
		// Only strict reload retains the file. A legacy patch clears the last strict candidate.
		remember_reload(m,data);
	} else {
		hl_free(&code->alloc);
		free(data.bytes);
	}
	return result;
on_exception:
	if( !strict ) m->file_time = time;
	hl_code_free(code);
	remember_reload(m,data);
	finish_reload(m);
	hl_rethrow(exc);
}

static hl_reload_result reload_file( vbyte *alt_file, bool strict ) {
	main_context *m = main_ctx;
	// The patcher shares its JIT and globals until the candidate entry point has returned.
	hl_global_lock(true);
	bool busy = m->reloading;
	m->reloading = true;
	hl_global_lock(false);
	if( busy )
		return HL_RELOAD_ERROR;
	hl_reload_result result = reload_candidate(alt_file,strict);
	finish_reload(m);
	return result;
}

static bool check_reload( vbyte *alt_file ) {
	return reload_file(alt_file,false) == HL_RELOAD_APPLIED;
}

static hl_reload_result check_reload_strict( vbyte *alt_file ) {
	return reload_file(alt_file,true);
}

// the module of a plugin, initialized but not started. NULL if it could not be loaded : nothing of it is kept
static hl_module *load_plugin_module( pchar *file, bool unloadable ) {
	char *error_msg = NULL;
	hl_code *code = load_code(file, &error_msg, false, !unloadable && hl_setup.is_debugger_enabled);
	if( code == NULL )
		return NULL;
	int i;
	for(i=0;i<code->ntypes;i++) {
		hl_type *t1 = code->types[i];
		if( t1->kind != HOBJ && t1->kind != HSTRUCT ) continue;
		hl_type *t2 = hl_module_resolve_type(main_ctx->m, t1, false);
		// ensure that cast will work between types !
		if( t2 ) t1->obj->name = t2->obj->name;
	}
	hl_module *m = hl_module_alloc(code);
	if( m != NULL ) {
		m->unloadable = unloadable;
		if( !hl_module_init(m,0) ) {
			hl_module_free(m);
			m = NULL;
		}
	}
	hl_code_free(code);
	if( m == NULL ) {
		free(code->raw_data);
		hl_free(&code->alloc);
	}
	return m;
}

static bool load_plugin( pchar *file ) {
	hl_module *m = load_plugin_module(file,false);
	if( m == NULL )
		return false;
	vclosure cl;
	cl.t = m->code->functions[m->functions_indexes[m->code->entrypoint]].type;
	cl.fun = m->functions_ptrs[m->code->entrypoint];
	cl.hasValue = 0;
 	hl_dyn_call(&cl,NULL,0);
	return true;
}

// The module does not own its code : hl_module_free leaves code->alloc (types, strings, globals,
// debug infos and the hl_code itself) to its caller, as a hot reload patch keeps using it.
// Once it is freed, the string and bytes constants of the plugin are gone as well as its types.
static void free_plugin( hl_module *m ) {
	hl_code *code = m->code;
	hl_gc_forget_types(&code->alloc);
	hl_module_remove(m);
	hl_free(&code->alloc);
}

// Plugin load/unload registry. load_plugin (above) keeps no handle to the loaded module, so it
// can never be freed. These mirror load_plugin but track each loaded plugin by id so the host can
// later unload that specific module (the editor reloads a project by unload + reload).
static hl_module **plugins = NULL;
static int plugins_count = 0;

// the message of an exception thrown by a plugin : reading it can run plugin code (toString), which can throw again
static const uchar *plugin_error_message( vdynamic *exc ) {
	hl_trap_ctx trap;
	const uchar *msg;
	hl_trap(trap, exc, on_exception);
	msg = hl_to_string(exc);
	hl_endtrap(trap);
	return msg;
on_exception:
	hl_endtrap(trap);
	return USTR("(no message)");
}

static int load_plugin_id( pchar *file ) {
	hl_module *m = load_plugin_module(file,true);
	if( m == NULL )
		return -1;
	int i;
	// register, reusing a freed slot so the table does not grow per reload
	int id = -1;
	for(i=0;i<plugins_count;i++)
		if( plugins[i] == NULL ) { id = i; break; }
	if( id < 0 ) {
		hl_module **np = (hl_module**)malloc(sizeof(void*)*(plugins_count+1));
		memcpy(np, plugins, sizeof(void*)*plugins_count);
		free(plugins);
		plugins = np;
		id = plugins_count++;
	}
	plugins[id] = m;
	vclosure cl;
	cl.t = m->code->functions[m->functions_indexes[m->code->entrypoint]].type;
	cl.fun = m->functions_ptrs[m->code->entrypoint];
	cl.hasValue = 0;
	bool isExc = false;
	vdynamic *exc = hl_dyn_call_safe(&cl,NULL,0,&isExc);
	if( isExc ) {
		// the thrown value is most likely of a plugin type : it would not survive the module,
		// so only its message is kept and thrown again as a host error (see hl_setup.load_plugin_id in hl.h)
		vdynamic *err = hl_alloc_strbytes(USTR("Plugin entry point failed : %s"), plugin_error_message(exc));
		plugins[id] = NULL;
		free_plugin(m);
		hl_throw(err);
	}
	return id;
}

// does not check that the plugin is unused, and frees the id for reuse (see hl_setup.unload_plugin in hl.h)
static bool unload_plugin( int id ) {
	if( id < 0 || id >= plugins_count || plugins[id] == NULL )
		return false;
	free_plugin(plugins[id]);
	plugins[id] = NULL;
	return true;
}

static vdynamic *resolve_type( hl_type *t, hl_type *gt ) {
	hl_type *t2 = hl_module_resolve_type(main_ctx->m, t, true);
	if( t2 == NULL || (t2->kind != HOBJ && t2->kind != HSTRUCT))
		return NULL;
	hl_module_context *m = t->obj->m;
	hl_module_context *m2 = t2->obj->m;
	hl_type *gt2 = hl_module_resolve_type(main_ctx->m, gt, true);
	if( gt2 == NULL )
		return NULL;
	// patch bindings (constructor, etc.)
	int i;
	for(i=0;i<gt->obj->nbindings;i++) {
		int mid1 = gt->obj->bindings[(i<<1)|1];
		int mid2 = gt2->obj->bindings[(i<<1)|1];
		void *fun1 = m->functions_ptrs[mid1];
		void **fun2 = &m2->functions_ptrs[mid2];
		hl_jit_patch_method(fun1,fun2);
	}
	// patch methods
	for(i=0;i<t->obj->nproto;i++) {
		int mid1 = t->obj->proto[i].findex;
		int mid2 = t2->obj->proto[i].findex;
		void *fun1 = m->functions_ptrs[mid1];
		void **fun2 = &m2->functions_ptrs[mid2];
		hl_jit_patch_method(fun1,fun2);
	}
	return (vdynamic*)*t2->obj->global_value;
}

#ifdef HL_VCC
// this allows some runtime detection to switch to high performance mode
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#endif

#if defined(HL_LINUX) || defined(HL_MAC)
#include <signal.h>
static void handle_signal( int signum ) {
	signal(signum, SIG_DFL);
	printf("SIGNAL %d[%s]\n",signum,strsignal(signum));
	if( hl_get_thread() != NULL ) {
		hl_dump_stack();
	}
	fflush(stdout);
	raise(signum);
}
static void setup_handler() {
	struct sigaction act;
	act.sa_sigaction = NULL;
	act.sa_handler = handle_signal;
	act.sa_flags = 0;
	sigemptyset(&act.sa_mask);
	signal(SIGPIPE, SIG_IGN);
	sigaction(SIGSEGV,&act,NULL);
	sigaction(SIGTERM,&act,NULL);
}
#else
static void setup_handler() {
}
#endif

#ifdef HL_WIN
int wmain(int argc, pchar *argv[]) {
#else
int main(int argc, pchar *argv[]) {
#endif
	static vclosure cl;
	pchar *file = NULL;
	char *error_msg = NULL;
	int debug_port = -1;
	bool debug_wait = false;
	bool debug_opt = false;
	bool hot_reload = false;
	bool dump = false;
	int profile_count = -1;
	main_context ctx = { 0 };
	bool isExc = false;
	int first_boot_arg = -1;
	argv++;
	argc--;

	while( argc ) {
		pchar *arg = *argv++;
		argc--;
		if( pcompare(arg,PSTR("--debug")) == 0 ) {
			if( argc-- == 0 ) break;
			debug_port = ptoi(*argv++);
			continue;
		}
		if( pcompare(arg,PSTR("--debug-wait")) == 0 ) {
			debug_wait = true;
			continue;
		}
		if( pcompare(arg,PSTR("--debug-opt")) == 0 ) {
			debug_opt = true;
			continue;
		}
		if( pcompare(arg,PSTR("--version")) == 0 ) {
			printf("%d.%d.%d",HL_VERSION>>16,(HL_VERSION>>8)&0xFF,HL_VERSION&0xFF);
			return 0;
		}
#		ifdef HL_DEBUG
		if( pcompare(arg,PSTR("--dump")) == 0 ) {
			dump = true;
			continue;
		}
#		endif
		if( pcompare(arg,PSTR("--hot-reload")) == 0 ) {
			hot_reload = true;
			continue;
		}
		if( pcompare(arg,PSTR("--profile")) == 0 ) {
			if( argc-- == 0 ) break;
			profile_count = ptoi(*argv++);
			continue;
		}
		if( *arg == '-' || *arg == '+' ) {
			if( first_boot_arg < 0 ) first_boot_arg = argc + 1;
			// skip value
			if( argc && **argv != '+' && **argv != '-' ) {
				argc--;
				argv++;
			}
			continue;
		}
		file = arg;
		break;
	}
	if( file == NULL ) {
		FILE *fchk;
		file = PSTR("hlboot.dat");
		fchk = pfopen(file,"rb");
		if( fchk == NULL ) {
			printf("HL/JIT %d.%d.%d (c)2015-2026 Haxe Foundation\n  Usage : hl [--debug <port>] [--debug-wait] <file>\n",HL_VERSION>>16,(HL_VERSION>>8)&0xFF,HL_VERSION&0xFF);
#			ifdef HL_DEBUG
			printf("  Debug : hl --dump <file> to dump the jit code without running it\n");
#			endif
			return 1;
		}
		fclose(fchk);
		if( first_boot_arg >= 0 ) {
			argv -= first_boot_arg;
			argc = first_boot_arg;
		}
	}
	hl_global_init();
	hl_setup.file_path = file;
	hl_setup.sys_args = (pchar**)argv;
	hl_setup.sys_nargs = argc;
	hl_sys_init();
	hl_register_thread(&ctx);
	main_ctx = &ctx;
	ctx.file = file;
	hl_setup.hot_reload = hot_reload;
	ctx.code = load_code(file, &error_msg, true, hot_reload && debug_port > 0);
	if( ctx.code == NULL ) {
		if( error_msg ) printf("%s\n", error_msg);
		return 1;
	}
	ctx.m = hl_module_alloc(ctx.code);
	if( ctx.m == NULL )
		return 2;
	if( !hl_module_init(ctx.m,(hot_reload?HL_MODULE_HOT_RELOAD:0) | (dump?HL_MODULE_DUMP:0) | (debug_port > 0 && !debug_opt?HL_MODULE_DEBUG:0)) )
		return 3;
	if( hot_reload ) {
		if( ctx.code->version >= 7 ) {
			hl_hot_reload_file_init(ctx.file, ctx.code);
			hl_setup.reload_check = check_reload_bytecode7;
		} else {
			ctx.file_time = pfiletime(ctx.file);
			hl_setup.reload_check = check_reload;
			hl_setup.reload_check_strict = check_reload_strict;
		}
	}
	hl_setup.load_plugin = load_plugin;
	hl_setup.load_plugin_id = load_plugin_id;
	hl_setup.unload_plugin = unload_plugin;
	hl_setup.resolve_type = resolve_type;
	hl_code_free(ctx.code);
	if( dump ) {
		// the code has been dumped while jitting, don't run it
		hl_module_free(ctx.m);
		hl_free(&ctx.code->alloc);
		hl_global_free();
		return 0;
	}
	if( debug_port > 0 && !hl_module_debug(ctx.m,debug_port,debug_wait) ) {
		fprintf(stderr,"Could not start debugger on port %d\n",debug_port);
		return 4;
	}
	cl.t = ctx.code->functions[ctx.m->functions_indexes[ctx.m->code->entrypoint]].type;
	cl.fun = ctx.m->functions_ptrs[ctx.m->code->entrypoint];
	cl.hasValue = 0;
	setup_handler();
	hl_profile_setup(profile_count);
	ctx.ret = hl_dyn_call_safe(&cl,NULL,0,&isExc);
	hl_profile_end();
	if( isExc ) {
		hl_print_uncaught_exception(ctx.ret);
		hl_debug_break();
#ifdef HL_THREADS
		hl_gc_major();
#else
		hl_global_free();
#endif
		return 1;
	}
#ifdef HL_THREADS
	// other threads may still be running and crash if globals are freed, so only run a gc here
	hl_gc_major();
#else
	hl_module_free(ctx.m);
	hl_free(&ctx.code->alloc);
	hl_global_free();
#endif
	return 0;
}

