import sdl.GL;
import sdl.Sdl;
import sdl.Window;
import sys.FileSystem;
import sys.io.File;

class SdlWindowContext {
	static inline var BUFFER_VALUE = 0x121F593D;

	static function check(condition:Bool, stage:String) {
		if (!condition)
			throw stage + ": " + Sdl.getError();
	}

	static function checkBuffer(stage:String) {
		var bytes = new hl.Bytes(4);
		bytes.setI32(0, 0);
		GL.getBufferSubData(GL.ARRAY_BUFFER, 0, bytes, 0, 4);
		check(GL.getError() == GL.NO_ERROR && bytes.getI32(0) == BUFFER_VALUE, stage + " buffer contents");
	}

	static function draw(window:Window, r:Int, g:Int, b:Int, stage:String) {
		GL.clearColor(r, g, b, 1);
		GL.clear(GL.COLOR_BUFFER_BIT);
		var pixel = new hl.Bytes(4);
		pixel.setI32(0, 0);
		GL.readPixels(16, 16, 1, 1, GL.RGBA, GL.UNSIGNED_BYTE, pixel);
		check(GL.getError() == GL.NO_ERROR && pixel[0] == r * 255 && pixel[1] == g * 255 && pixel[2] == b * 255,
			stage + " OpenGL pixel " + [pixel[0], pixel[1], pixel[2]]);
		window.present();
	}

	static function capture(directory:String, stage:String) {
		File.saveContent(directory + "/" + stage + ".ready", stage);
		var deadline = haxe.Timer.stamp() + 12;
		while (!FileSystem.exists(directory + "/" + stage + ".captured")) {
			check(haxe.Timer.stamp() < deadline, "X11 capture timed out at " + stage);
			Sdl.processEvents(_ -> true);
			Sys.sleep(0.025);
		}
	}

	static function testWindowSwitching(directory:String) {
		var source = new Window("HL GL Source", 96, 96, 20, 30);
		var target = new Window("HL GL Target", 80, 72, 180, 40);
		source.renderTo();

		var buffer = GL.createBuffer();
		var bytes = new hl.Bytes(4);
		bytes.setI32(0, BUFFER_VALUE);
		GL.bindBuffer(GL.ARRAY_BUFFER, buffer);
		GL.bufferData(GL.ARRAY_BUFFER, 4, bytes, GL.STATIC_DRAW);
		checkBuffer("source after legacy bind");
		draw(source, 1, 0, 0, "source before switch");

		check(target.renderToWithContext(source), "bind source context to target");
		checkBuffer("target");
		draw(target, 0, 1, 0, "target");

		check(source.renderToWithContext(source), "restore source");
		checkBuffer("restored source");
		draw(source, 0, 0, 1, "restored source");
		capture(directory, "both");

		var vulkan = new Window("HL Vulkan", 64, 64, 320, 40, Window.SDL_WINDOW_VULKAN);
		check(!vulkan.renderToWithContext(source), "reject Vulkan target");
		check(!source.renderToWithContext(vulkan), "reject context-free Vulkan source");
		check(!source.renderToWithContext(null), "reject missing source");
		check(source.renderToWithContext(source), "restore source after refusal");
		checkBuffer("after refused bindings");
		vulkan.destroy();

		check(target.renderToWithContext(source), "bind before closing target");
		target.destroy();
		check(!target.renderToWithContext(source), "reject closed target");
		check(!source.renderToWithContext(target), "reject closed source");
		check(source.renderToWithContext(source), "restore after closing bound target");
		checkBuffer("source after target destruction");
		draw(source, 1, 0, 1, "source after target destruction");
		capture(directory, "closed");

		GL.deleteBuffer(buffer);
		source.destroy();
	}

	static function testLegacyLibrary() {
		var source = new Window("HL GL Legacy", 64, 64);
		check(!source.renderToWithContext(source), "reject bind when the checked native is missing");
		source.renderTo();
		draw(source, 1, 0, 0, "legacy binding");
		source.destroy();
	}

	static function testWglRecovery() {
		check(Sys.systemName() == "Windows", "WGL test requires Windows");
		var source = new Window("HL WGL Source", 64, 64);
		var reportContextError = Sdl.onGlContextError;
		// Drivers can select the same pixel format for different attribute sets.
		// Try several sets and require an actual WGL rejection for this test.
		for (options in [[0, 0, 1], [16, 0, 1], [24, 8, 4]]) {
			Sdl.setGLOptions(3, 2, options[0], options[1], 1, options[2]);
			Sdl.onGlContextError = () -> throw "Unsupported WGL target context";
			var target:Window = null;
			try {
				target = new Window("HL WGL Target", 64, 64);
			} catch (_:Dynamic) {}
			Sdl.onGlContextError = reportContextError;
			if (target == null)
				continue;
			check(source.renderToWithContext(source), "make source current before incompatible bind");
			if (!target.renderToWithContext(source)) {
				check(source.renderToWithContext(source), "restore source after incompatible WGL bind");
				draw(source, 1, 0, 1, "WGL recovery");
				target.destroy();
				source.destroy();
				return;
			}
			check(source.renderToWithContext(source), "restore source after compatible WGL bind");
			target.destroy();
		}
		throw "No WGL candidate produced an incompatible bind";
	}

	static function main() {
		var args = Sys.args();
		if (args.length != 1)
			throw "Expected a capture directory, --wgl, or --legacy-library";

		if (args[0] == "--wgl")
			Sdl.setHint("SDL_VIDEO_FORCE_EGL", "0");
		Sdl.init();
		Sdl.setGLOptions();
		switch (args[0]) {
			case "--legacy-library": testLegacyLibrary();
			case "--wgl": testWglRecovery();
			case directory: testWindowSwitching(directory);
		}
		Sdl.quit();
		Sys.println("SDL window context test passed");
	}
}
