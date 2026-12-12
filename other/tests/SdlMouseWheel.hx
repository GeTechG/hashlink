import sdl.Sdl;
import sdl.Window;

// Run via sdl-mouse-wheel.sh.
class SdlMouseWheel {
	static function main() {
		Sdl.init();
		var first = new Window("Wheel test 1", 160, 100);
		var second = new Window("Wheel test 2", 160, 100);
		var firstId = first.id, secondId = second.id;
		if( firstId == 0 || secondId == 0 || firstId == secondId ) throw "Expected distinct SDL window IDs";
		Sdl.processEvents(_ -> false);

		// The interposer queues wheel events for these titles.
		first.title = "SDL wheel probe first";
		second.title = "SDL wheel probe second";
		var expected = [
			{windowId: firstId, x: 0.25, y: -0.75, mouseX: 17, mouseY: 23},
			{windowId: firstId, x: -0.25, y: 0.75, mouseX: 17, mouseY: 23},
			{windowId: secondId, x: 0.0, y: -0.5, mouseX: 31, mouseY: 43},
			{windowId: secondId, x: 0.25, y: 0.0, mouseX: 37, mouseY: 47},
		];
		var count = 0;
		Sdl.processEvents(event -> {
			if( event.type == MouseWheel ) {
				if( count >= expected.length ) throw "Unexpected wheel event";
				var sample = expected[count++];
				if( event.wheelDeltaX != sample.x || event.wheelDelta != sample.y )
					throw 'Wheel event $count expected deltas ${sample.x}, ${sample.y}, got ${event.wheelDeltaX}, ${event.wheelDelta}';
				if( event.windowId != sample.windowId || event.mouseX != sample.mouseX || event.mouseY != sample.mouseY )
					throw 'Wheel event $count expected window ${sample.windowId} at ${sample.mouseX}, ${sample.mouseY}, got ${event.windowId} at ${event.mouseX}, ${event.mouseY}';
			}
			return false;
		});
		if( count != expected.length ) throw 'Expected ${expected.length} wheel events, got $count';

		second.destroy();
		first.destroy();
		Sdl.quit();
		Sys.println("SDL mouse wheel events passed");
	}
}
