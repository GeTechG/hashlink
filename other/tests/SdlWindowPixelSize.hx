import sdl.Sdl;
import sdl.Window;

// Run with SDL_VIDEO_DRIVER=offscreen after building hl and sdl.hdll.
class SdlWindowPixelSize {
	static function checkSize(window:Window, width:Int, height:Int) {
		var size = window.getSizeInPixels();
		if( size == null || size.width != width || size.height != height )
			throw 'Expected drawable size ${width}x${height}, got $size';
	}

	static function main() {
		Sdl.init();
		var window = new Window("SDL drawable size", 160, 100);
		checkSize(window, 160, 100);
		Sdl.processEvents(_ -> false);

		var windowId = window.id;
		var resized = false, pixelSizeChanged = false;
		window.resize(240, 140);
		var deadline = haxe.Timer.stamp() + 5;
		while( (!resized || !pixelSizeChanged) && haxe.Timer.stamp() < deadline ) {
			Sdl.processEvents(event -> {
				if( event.type == WindowState && event.windowId == windowId ) {
					if( event.state == Resize ) resized = true;
					if( event.state == PixelSizeChanged ) {
						checkSize(window, 240, 140);
						pixelSizeChanged = true;
					}
				}
				return false;
			});
			Sys.sleep(0.01);
		}

		if( !resized || !pixelSizeChanged ) throw 'Missing resize event ($resized, $pixelSizeChanged)';
		if( window.width != 240 || window.height != 140 ) throw "Incorrect logical size";
		window.destroy();
		if( window.getSizeInPixels() != null ) throw "Closed window returned a drawable size";
		Sdl.quit();
		Sys.println("SDL drawable size and resize events passed");
	}
}
