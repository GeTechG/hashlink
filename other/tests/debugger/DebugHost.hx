class DebugHost {

	@:hlNative("?std", "sys_load_plugin_id") static function loadPluginId( file : hl.Bytes ) : Int { return -1; }
	@:hlNative("?std", "sys_unload_plugin") static function unloadPlugin( id : Int ) : Bool { return false; }
	@:hlNative("?std", "sys_load_plugin") static function loadPlugin( file : hl.Bytes ) : Bool { return false; }

	static function checkpoint( message : String ) {
		Sys.println(message);
		Sys.stdout().flush();
		Sys.stdin().readLine();
	}

	static function main() {
		var file = @:privateAccess Sys.args()[0].bytes;
		checkpoint("ready");

		var id = loadPluginId(file);
		if( id < 0 || !unloadPlugin(id) )
			throw "Could not load and unload the plugin";
		checkpoint("unloaded");

		if( !loadPlugin(file) )
			throw "Could not load the permanent plugin";
		checkpoint("permanent plugin loaded");
	}
}
