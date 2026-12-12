import sdl.Sdl;
import sdl.Window;

// Run via sdl-window-pixel-size.sh.
class SdlWindowPixelSize {
	static function checkSize(window:Window, width:Int, height:Int) {
		var size = window.getSizeInPixels();
		if( size == null || size.width != width || size.height != height )
			throw 'Expected drawable size ${width}x${height}, got $size';
	}

	static function testResize(window:Window) {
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
		Sys.println("SDL drawable size and resize events passed");
	}

	static function testDistinctMetrics(window:Window) {
		checkSize(window, 177, 131);
		Sdl.processEvents(_ -> false);

		// The interposer queues a scale change for this title without resizing.
		window.title = "SDL display scale probe";
		var windowId = window.id;
		var scaleChanged = false;
		Sdl.processEvents(event -> {
			if( event.type == WindowState && event.windowId == windowId ) {
				if( event.state == Resize ) throw "Unexpected logical resize";
				if( event.state == DisplayScaleChanged ) scaleChanged = true;
			}
			return false;
		});

		if( !scaleChanged ) throw "Missing display-scale event";
		if( window.width != 160 || window.height != 100 ) throw "Incorrect logical size";
		Sys.println("Distinct drawable dimensions and independent display-scale event passed");
	}

	static function main() {
		Sdl.init();
		var window = new Window("SDL drawable size", 160, 100);
		if( Sys.args()[0] == "--interposed" )
			testDistinctMetrics(window);
		else
			testResize(window);
		window.destroy();
		if( window.getSizeInPixels() != null ) throw "Closed window returned a drawable size";
		Sdl.quit();
	}
}
