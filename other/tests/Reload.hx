// hot reload (hl --hot-reload + sys_check_reload) : the module is patched with the same program built with -D v2
// value() is recompiled and has to call base()/Counter that stay in the first module, through calls and closures
// an optional second file built with -D v2 -D bad is tried first : it has the same value() but is refused,
// which should leave nothing behind (v2 still applies, no GC root is kept)
// optional third and fourth files built with -D v3 and -D v4 are applied after v2 : each of them replaces a string
// constant, so adds a global, and the one of v4 should not take the place of the one of v3
// an optional fifth file built with -D v4 -D many adds more globals than a module can take and should be refused
// an optional sixth file built with -D v4 -D v5 adds a string constant : the globals that follow are moved,
// which should not change the entry point nor float() (a single change is reported), and the core types (Float)
// are found in the globals they had, with the value they had before the first patch
// an optional seventh file built with -D v4 -D v5 -D v6 adds a class : the entry point is recompiled,
// it should only register the new class and not run main() again
// an optional eighth file built with -D v4 -D v5 -D v6 -D some adds most of the globals a module can take :
// the seventh file applied again adds none, so it should not be refused for the globals it does not have
// an optional ninth file built with -D v4 -D v5 -D v6 -D v7 has an entry point that throws once the core types
// are allocated again (Type.initEnum is replaced by Strings.failing, the static initialisers are not run by a patch) :
// the patch is applied, the error reaches the caller, the core types (Float) are still the ones they were,
// and the same file is not applied again
class Strings {
	public static macro function many( n : Int ) {
		return haxe.macro.Context.parse("[" + [for( i in 0...n ) '"s$i"'].join(",") + "]", haxe.macro.Context.currentPos());
	}

	public static macro function reloadBytes() {
		var hex = haxe.macro.Context.defined("strict_bytes") ? "410043" : "410042";
		haxe.macro.Context.addResource("reload-bytes",haxe.io.Bytes.ofHex(hex));
		return macro null;
	}
	#if macro
	// --macro addGlobalMetadata('Type','@:build(Strings.failing())') : the entry point calls Type.initEnum
	public static function failing() {
		var fields = haxe.macro.Context.getBuildFields();
		for( f in fields )
			switch( f.kind ) {
			case FFun(fun) if( f.name == "initEnum" ): fun.expr = macro throw "init failed";
			default:
			}
		return fields;
	}

	public static function reloadHook() {
		var fields = haxe.macro.Context.getBuildFields();
		for( f in fields )
			switch( f.kind ) {
			case FFun(fun) if( f.name == "initEnum" ):
				var original = fun.expr;
				fun.expr = macro {
					var hook = Reload.onReloadEntry;
					if( hook != null ) hook();
					$original;
				};
			default:
			}
		return fields;
	}
	#end
}

#if !macro
#if strict_reload
typedef StrictArgument = #if strict_signature Float #else Int #end;
typedef StrictNestedResult = #if strict_nested Float #else Int #end;

@:keep class StrictTwinA {}
@:keep class StrictTwinB {}

class StrictParent {
	public function new() {}
	public function get( offset : StrictArgument ) : Int return Std.int(offset);
}

class StrictCounter extends StrictParent {
	#if strict_layout
	var right : Int;
	var left : Int;
	#else
	var left : Int;
	var right : Int;
	#end
	@:keep var nested : Void -> (Void -> (Void -> StrictNestedResult));

	public function new() {
		super();
		left = 10;
		right = 20;
	}

	@:noInline static function call( f : Int -> Int, value : Int ) : Int {
		return f(value);
	}

	override public function get( offset : StrictArgument ) : Int {
		var value = call(n -> n,left);
		#if strict_body
		value = call(n -> n + (#if strict_body_again 2 #else 1 #end),value);
		#end
		return value + Std.int(offset);
	}
}
#end

class Counter {
	public var n : Int;
	public function new( n : Int ) {
		this.n = n;
	}
	public function get() : Int {
		return n;
	}
}

#if bad
class Extra {
	public static var counter = new Counter(1);
}
#end

#if v6
class Added {
	public var n = 5;
	public function new() {
	}
}
#end

class Reload {

	static var counter = new Counter(100);

	static function base() : Int {
		return 40;
	}

	static function call( f : Void -> Int ) : Int {
		return f();
	}

	static function value() : Int {
		return base() + call(base) + call(counter.get) + #if (v2 || v3 || v4) 2 #else 1 #end;
	}

	static function many() : Int {
		#if many
		return Strings.many(5000).length;
		#elseif some
		return Strings.many(3000).length;
		#else
		return 0;
		#end
	}

	static function added4() : String {
		return #if v4 "new4" #else "old4" #end;
	}

	// the global of Float comes after the ones of the strings
	static function added5( float : Dynamic ) : String {
		return #if v5 "new5" + Std.string("!") #else "old5" #end + (float == Float);
	}

	static function float() : Dynamic {
		return Float;
	}

	static function added6() : String {
		return #if v6 "new6" + new Added().n #else "old6" #end + (Type.resolveClass("Added") != null);
	}

	static function added7() : String {
		return #if v7 "new7" #else "old7" #end;
	}

	// when it applies the next patch, it keeps running its current code and constant
	static function added3( ?next : String ) : String {
		if( next != null ) reload(next);
		return #if (v3 || v4) "new3" #else "old3" #end;
	}

	static function refused() : Int {
		#if bad
		// the inner closure can't be resolved by the patch
		var k = Extra.counter.n;
		var f = function() { var g = function() return k; return call(g); };
		return call(f);
		#else
		return 0;
		#end
	}

	@:hlNative("std","sys_check_reload") static function checkReload( ?alt : hl.Bytes ) : Bool {
		return false;
	}

	static function reload( file : String ) : Bool {
		// the file time has a one second precision and has to differ from the previous one
		Sys.sleep(1.1);
		var tmp = Sys.programPath() + ".reload";
		sys.io.File.copy(file, tmp);
		var r = checkReload(Sys.systemName() == "Windows" ? @:privateAccess tmp.bytes : @:privateAccess tmp.toUtf8());
		sys.FileSystem.deleteFile(tmp);
		return r;
	}

	// number of GC roots, read from a memory dump (see hl_gc_dump_memory)
	static function roots() : Int {
		var tmp = Sys.programPath() + ".dump";
		hl.Gc.dumpMemory(tmp);
		var f = sys.io.File.read(tmp);
		f.seek(4, SeekBegin);
		var ptr = f.readInt32() & 1 != 0 ? 8 : 4;
		f.seek(8, SeekCur); // private data, mark stack
		for( i in 0...f.readInt32() ) {
			f.seek(ptr, SeekCur);
			var noptr = f.readInt32() & 2 != 0;
			var size = f.readInt32();
			f.seek(4, SeekCur);
			while( f.readInt32() | (ptr == 8 ? f.readInt32() : 0) != 0 ) {
				var bsize = f.readInt32();
				if( noptr && bsize >= ptr ) f.seek(ptr, SeekCur);
			}
			if( !noptr ) f.seek(size, SeekCur);
		}
		var n = f.readInt32();
		f.close();
		sys.FileSystem.deleteFile(tmp);
		return n;
	}

	@:hlNative("std","sys_check_reload_strict") static function checkReloadStrict( ?alt : hl.Bytes ) : Int {
		return -2;
	}

	static function strictReload( file : String ) : Int {
		return checkReloadStrict(Sys.systemName() == "Windows" ? @:privateAccess file.bytes : @:privateAccess file.toUtf8());
	}

	#if strict_reload
	static var strictState = new Counter(77);
	public static var onReloadEntry : Void -> Void;

	#if strict_native
	@:hlNative("std","reload_test_missing_primitive") static function missingNative() : Int {
		return 0;
	}
	#end

	static function companion() : Int {
		return #if strict_layout 2 #elseif strict_native missingNative() #else 1 #end;
	}

	static function literalByte() : Int {
		Strings.reloadBytes();
		var resources = @:privateAccess haxe.Resource.content;
		resources = untyped $resources();
		if( @:privateAccess String.fromUCS2(resources[0].name) != "reload-bytes" )
			throw "Missing byte literal fixture";
		return @:privateAccess resources[0].data.getUI8(2);
	}

	static function literalString() : Int {
		var text = #if strict_string "A\x00C" #else "A\x00B" #end;
		return text.charCodeAt(2);
	}

	static function duplicateLayout() : Int {
		var program = Sys.programPath();
		var code = sys.io.File.getBytes(program);
		var name = haxe.io.Bytes.ofString("StrictTwinB");
		var raw = hl.Bytes.fromBytes(code);
		var rawName = hl.Bytes.fromBytes(name);
		var changed = false;
		for( i in 0...(code.length - name.length + 1) ) {
			if( raw.compare(i,rawName,0,name.length) != 0 ) continue;
			// Reuse the other class name without changing the bytecode table lengths.
			code.set(i + name.length - 1,"A".code);
			changed = true;
		}
		if( !changed ) throw "Missing named layout fixture";
		var candidate = program + ".duplicate";
		sys.io.File.saveBytes(candidate,code);
		var result = strictReload(candidate);
		sys.FileSystem.deleteFile(candidate);
		return result;
	}

	static function captureInts( a : Int, b : Int ) : Void -> Int {
		return () -> a + b;
	}

	static function captureMixed( a : Int, b : Float ) : Void -> Float {
		return () -> a + b;
	}

	static function main() {
		var args = Sys.args();
		if( args.length == 0 ) {
			if( checkReloadStrict() != -2 ) throw "Reload is disabled";
			return;
		}
		var live : StrictParent = new StrictCounter();
		var ints = captureInts(4,5);
		var mixed = captureMixed(6,0.5);
		var saved = strictState;
		var r0 = roots();
		if( live.get(0) != 10 || checkReloadStrict() != 0 ) throw "Running program should be unchanged";
		if( ints() != 9 || mixed() != 6.5 ) throw "Unchanged reload should preserve both live closures";
		if( strictReload(Sys.programPath() + ".missing") != -2 ) throw "Missing candidate should report an error";
		if( strictReload(args[0]) != -1 ) throw "Swapped fields should require a restart";
		if( strictReload(args[1]) != -1 ) throw "Changed virtual signature should require a restart";
		if( strictReload(args[2]) != -1 ) throw "Changed nested field type should require a restart";
		if( duplicateLayout() != -1 ) throw "Duplicating a layout must not replace another live type";
		if( strictReload(args[3]) != -2 ) throw "Missing native should report an error";
		if( live.get(0) != 10 || new StrictCounter().get(0) != 10 || companion() != 1 )
			throw "A refused patch changed live methods";
		if( roots() != r0 || strictState != saved || strictState.get() != 77 )
			throw "A refused patch changed live globals";
		if( literalString() != 0x42 || strictReload(args[4]) != 1 || literalString() != 0x43 )
			throw "A change after a NUL should patch the string literal";
		if( strictReload(args[4]) != 0 ) throw "Applied string should now be unchanged";
		var original = literalByte();
		var applied = strictReload(args[5]);
		var patched = literalByte();
		if( original != 0x42 || applied != 1 || patched != 0x43 )
			throw 'Byte literal patch did not apply ($original, $applied, $patched)';
		if( strictReload(args[5]) != 0 ) throw "Applied byte literal should now be unchanged";
		var nested = 0;
		onReloadEntry = () -> {
			nested++;
			if( strictReload(args[5]) != -2 ) throw "Reload from the patch entry point should be refused";
		};
		if( strictReload(args[6]) != 1 ) throw "Compatible body patch should apply";
		onReloadEntry = null;
		if( nested == 0 ) throw "The reload entry hook did not run";
		if( live.get(0) != 11 || new StrictCounter().get(0) != 11 ) throw "Live and fresh objects should use the new body";
		if( ints() != 9 || mixed() != 6.5 ) throw "Compatible body patch should preserve both live closures";
		if( strictReload(args[6]) != 0 ) throw "A candidate with a new local function should now be unchanged";
		if( strictReload(args[7]) != -1 || live.get(0) != 11 )
			throw "A changed local function outside the startup table should require a restart";
	}
	#else
	static function main() {
		var before = value();
		var float = float();
		var args = Sys.args();
		if( args.length > 1 ) {
			var r0 = roots();
			var r = reload(Sys.programPath()) || reload(Sys.programPath()) || reload(args[1]) || reload(args[1]);
			Sys.println("refused=" + !r + " value=" + value() + " roots=" + (roots() - r0));
		}
		Sys.println("before=" + before + " reloaded=" + reload(args[0]) + " value=" + value() + " refused=" + refused());
		if( args.length > 3 )
			Sys.println("added=" + added3() + added4() + " reloaded=" + reload(args[2]) + " added=" + added3(args[3]) + added4());
		if( args.length > 4 )
			Sys.println("many=" + reload(args[4]) + " " + many() + " added=" + added3() + added4());
		if( args.length > 5 )
			Sys.println("string=" + reload(args[5]) + " added=" + added5(float));
		if( args.length > 6 ) {
			Sys.println("class=" + reload(args[6]) + " added=" + added6() + " value=" + value());
			if( strictReload(args[6]) != -1 || strictReload(Sys.programPath()) != -1 )
				throw "A legacy layout change should require a restart in strict mode";
		}
		if( args.length > 7 )
			Sys.println("some=" + reload(args[7]) + " " + many() + " again=" + reload(args[6]) + " " + many());
		if( args.length > 8 ) {
			// the file is kept, so that it can be checked again with the same time
			var tmp = Sys.programPath() + ".reload";
			var path = Sys.systemName() == "Windows" ? @:privateAccess tmp.bytes : @:privateAccess tmp.toUtf8();
			Sys.sleep(1.1);
			sys.io.File.copy(args[8], tmp);
			var err = try "" + checkReload(path) catch( e : Dynamic ) Std.string(e);
			var again = try "" + checkReload(path) catch( e : Dynamic ) Std.string(e);
			sys.FileSystem.deleteFile(tmp);
			Sys.println("failing=" + err + " again=" + again + " added=" + added7() + added5(float));
		}
	}
	#end

}
#end
