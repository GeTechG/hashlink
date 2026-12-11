import sdl.GL;
import sdl.Sdl;
import sdl.Window;

class SdlGlOptionalImports {
	static inline var GL_SHADER_STORAGE_BLOCK = 0x92E6;

	static function check(condition:Bool, stage:String) {
		if (!condition)
			throw stage + " (glError=0x" + StringTools.hex(GL.getError()) + ", sdl=" + Sdl.getError() + ")";
	}

	static function expectUnresolved(name:String, call:Void->Void) {
		var caught:String = null;
		try {
			call();
		} catch (e:Dynamic) {
			caught = Std.string(e);
		}
		check(caught != null && caught.indexOf("function not resolved") >= 0,
			name + " expected 'function not resolved', got: " + Std.string(caught));
	}

	static function testFramebufferAndProgram() {
		// Default framebuffer completeness
		GL.bindFramebuffer(GL.FRAMEBUFFER, null);
		check(GL.checkFramebufferStatus(GL.FRAMEBUFFER) == GL.FRAMEBUFFER_COMPLETE,
			"default framebuffer status");

		// Incomplete empty FBO
		var fbo = GL.createFramebuffer();
		check(fbo != null, "createFramebuffer");
		GL.bindFramebuffer(GL.FRAMEBUFFER, fbo);
		var incomplete = GL.checkFramebufferStatus(GL.FRAMEBUFFER);
		check(incomplete == GL.FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT,
			"empty framebuffer status expected INCOMPLETE_MISSING_ATTACHMENT, got 0x" + StringTools.hex(incomplete));

		// Complete FBO with RGBA8 color attachment
		var tex = GL.createTexture();
		check(tex != null, "createTexture");
		GL.bindTexture(GL.TEXTURE_2D, tex);
		GL.texImage2D(GL.TEXTURE_2D, 0, GL.RGBA8, 16, 16, 0, GL.RGBA, GL.UNSIGNED_BYTE, null);
		GL.framebufferTexture2D(GL.FRAMEBUFFER, GL.COLOR_ATTACHMENT0, GL.TEXTURE_2D, tex, 0);
		var complete = GL.checkFramebufferStatus(GL.FRAMEBUFFER);
		check(complete == GL.FRAMEBUFFER_COMPLETE,
			"complete framebuffer status expected FRAMEBUFFER_COMPLETE, got 0x" + StringTools.hex(complete));

		GL.bindFramebuffer(GL.FRAMEBUFFER, null);
		GL.deleteFramebuffer(fbo);
		GL.deleteTexture(tex);
		check(GL.getError() == GL.NO_ERROR, "framebuffer cleanup error");

		// Program creation and deletion (valid handle + null handle)
		var prog = GL.createProgram();
		check(prog != null, "createProgram");
		GL.deleteProgram(prog);
		check(GL.getError() == GL.NO_ERROR, "deleteProgram valid handle");
		GL.deleteProgram(null);
		check(GL.getError() == GL.NO_ERROR, "deleteProgram null handle");
	}

	static function testStrict33() {
		Sdl.setGLOptions(3, 3, 24, 8, Sdl.DOUBLE_BUFFER | Sdl.GL_CORE_PROFILE, 1);
		var win = new Window("HL GL 3.3 Core", 64, 64);
		check(GL.init(), "GL.init on strict 3.3 Core");
		var version:String = GL.getParameter(GL.VERSION);
		check(version != null && StringTools.startsWith(version, "3.3"),
			"expected GL 3.3 version string, got: " + version);
		testFramebufferAndProgram();
		win.destroy();
	}

	static function testMissingOptional() {
		Sdl.setGLOptions(3, 3, 24, 8, Sdl.DOUBLE_BUFFER | Sdl.GL_CORE_PROFILE, 1);
		var win = new Window("HL GL 3.3 Missing Optional", 64, 64);
		check(GL.init(), "GL.init with missing optional symbols");
		check(GL.getConfigParameter(0) == 0,
			"getConfigParameter(0) must be 0 when glMultiDrawElementsIndirect is NULL");

		check(!GL.setDebug(true), "setDebug(true) must return false when debug procs are NULL");
		check(GL.getError() == GL.NO_ERROR, "setDebug(true) must not leave a GL error");
		check(!GL.setDebug(false), "setDebug(false) must return false when debug procs are NULL");
		check(GL.getError() == GL.NO_ERROR, "setDebug(false) must not leave a GL error");

		var prog = GL.createProgram();
		check(prog != null, "createProgram for optional checks");
		var indirect = new hl.Bytes(20);

		expectUnresolved("memoryBarrier", () -> GL.memoryBarrier(GL.ALL_BARRIER_BITS));
		expectUnresolved("bindImageTexture", () -> GL.bindImageTexture(0, 0, 0, false, 0, GL.READ_ONLY, GL.RGBA8));
		expectUnresolved("texStorage2D", () -> GL.texStorage2D(GL.TEXTURE_2D, 1, GL.RGBA8, 4, 4));
		expectUnresolved("texStorage3D", () -> GL.texStorage3D(GL.TEXTURE_3D, 1, GL.RGBA8, 4, 4, 1));
		expectUnresolved("dispatchCompute", () -> GL.dispatchCompute(1, 1, 1));
		expectUnresolved("getProgramResourceIndex", () -> GL.getProgramResourceIndex(prog, GL_SHADER_STORAGE_BLOCK, "Test"));
		expectUnresolved("shaderStorageBlockBinding", () -> GL.shaderStorageBlockBinding(prog, 0, 0));
		expectUnresolved("multiDrawElementsIndirect", () -> GL.multiDrawElementsIndirect(GL.TRIANGLES, GL.UNSIGNED_INT, indirect, 1, 0));

		GL.deleteProgram(prog);
		check(GL.getError() == GL.NO_ERROR, "cleanup after missing optional calls");
		testFramebufferAndProgram();
		win.destroy();
	}

	static function testFullGl() {
		Sdl.setGLOptions(4, 3, 24, 8, Sdl.DOUBLE_BUFFER | Sdl.GL_CORE_PROFILE, 1);
		var win = new Window("HL GL 4.3 Core", 64, 64);
		check(GL.init(), "GL.init on 4.3+ Core");
		check(GL.getConfigParameter(0) == 1,
			"getConfigParameter(0) must be 1 when glMultiDrawElementsIndirect resolves");
		check(GL.setDebug(true), "setDebug(true) on 4.3+");
		check(GL.setDebug(false), "setDebug(false) on 4.3+");

		var tex = GL.createTexture();
		GL.bindTexture(GL.TEXTURE_2D, tex);
		GL.texStorage2D(GL.TEXTURE_2D, 1, GL.RGBA8, 4, 4);
		GL.memoryBarrier(GL.ALL_BARRIER_BITS);
		GL.deleteTexture(tex);
		check(GL.getError() == GL.NO_ERROR, "optional GL 4.2 calls on 4.3+ context");

		testFramebufferAndProgram();
		win.destroy();
	}

	static function testContextSwitch() {
		// Interposer treats the first live context as full GL 4.3+ and any other
		// live context as missing the 10 optional GL 4.2/4.3 symbols.
		Sdl.setGLOptions(4, 3, 24, 8, Sdl.DOUBLE_BUFFER | Sdl.GL_CORE_PROFILE, 1);
		var fullWin = new Window("HL GL Full Context", 64, 64);
		check(GL.getConfigParameter(0) == 1, "full context initial getConfigParameter(0)");
		check(GL.setDebug(true), "full context initial setDebug(true)");
		check(GL.setDebug(false), "full context initial setDebug(false)");
		GL.memoryBarrier(GL.ALL_BARRIER_BITS);
		check(GL.getError() == GL.NO_ERROR, "full context initial memoryBarrier");

		Sdl.setGLOptions(3, 3, 24, 8, Sdl.DOUBLE_BUFFER | Sdl.GL_CORE_PROFILE, 1);
		var strictWin = new Window("HL GL Strict Context", 64, 64);
		check(GL.getConfigParameter(0) == 0, "strict context initial getConfigParameter(0)");
		check(!GL.setDebug(true), "strict context initial setDebug(true)");
		expectUnresolved("strict context memoryBarrier", () -> GL.memoryBarrier(GL.ALL_BARRIER_BITS));

		// Switch back to fullWin WITHOUT calling GL.init()
		fullWin.renderTo();
		check(GL.getConfigParameter(0) == 1, "full context after renderTo getConfigParameter(0)");
		check(GL.setDebug(true), "full context after renderTo setDebug(true)");
		check(GL.setDebug(false), "full context after renderTo setDebug(false)");
		GL.memoryBarrier(GL.ALL_BARRIER_BITS);
		check(GL.getError() == GL.NO_ERROR, "full context after renderTo memoryBarrier");

		// Switch back to strictWin WITHOUT calling GL.init()
		strictWin.renderTo();
		check(GL.getConfigParameter(0) == 0, "strict context after renderTo getConfigParameter(0)");
		check(!GL.setDebug(true), "strict context after renderTo setDebug(true)");
		check(!GL.setDebug(false), "strict context after renderTo setDebug(false)");
		check(GL.getError() == GL.NO_ERROR, "strict context after renderTo setDebug error state");
		expectUnresolved("strict context after renderTo memoryBarrier", () -> GL.memoryBarrier(GL.ALL_BARRIER_BITS));
		expectUnresolved("strict context after renderTo multiDrawElementsIndirect",
			() -> GL.multiDrawElementsIndirect(GL.TRIANGLES, GL.UNSIGNED_INT, new hl.Bytes(20), 1, 0));

		// Switch via renderToWithContext back to fullWin's context on strictWin's surface
		check(strictWin.renderToWithContext(fullWin), "renderToWithContext(fullWin)");
		check(GL.getConfigParameter(0) == 1, "full context via renderToWithContext getConfigParameter(0)");
		GL.memoryBarrier(GL.ALL_BARRIER_BITS);
		check(GL.getError() == GL.NO_ERROR, "full context via renderToWithContext memoryBarrier");

		// Restore strictWin's own context
		check(strictWin.renderToWithContext(strictWin), "renderToWithContext(strictWin)");
		check(GL.getConfigParameter(0) == 0, "strict context restored getConfigParameter(0)");
		expectUnresolved("strict context restored memoryBarrier", () -> GL.memoryBarrier(GL.ALL_BARRIER_BITS));

		strictWin.destroy();
		fullWin.destroy();
	}

	static function main() {
		var args = Sys.args();
		if (args.length != 1)
			throw "Expected --strict-33, --missing-optional, --context-switch, or --full-gl";
		Sdl.init();
		switch (args[0]) {
			case "--strict-33": testStrict33();
			case "--missing-optional": testMissingOptional();
			case "--context-switch": testContextSwitch();
			case "--full-gl": testFullGl();
			case other: throw "Unknown mode: " + other;
		}
		Sdl.quit();
		Sys.println("SDL GL optional imports test passed (" + args[0] + ")");
	}
}
