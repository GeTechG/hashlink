import sdl.Event;
import sdl.Sdl;
import sdl.Window;
import sys.io.File;
import sys.thread.Mutex;
import sys.thread.Thread;

// Run via sdl-wait-event-timeout.sh.
class SdlWaitEventTimeout {
	static function describe(e:Event):String {
		return switch( e.type ) {
		case WindowState:
			'window:${e.windowId}:${e.state}';
		case KeyDown:
			'keydown:${e.windowId}:${e.keyCode}:${e.scanCode}:${e.keyRepeat}';
		case KeyUp:
			'keyup:${e.windowId}:${e.keyCode}:${e.scanCode}';
		case MouseDown:
			'mousedown:${e.windowId}:${e.button}:${e.mouseX}:${e.mouseY}';
		case Quit:
			'quit';
		case AppTerminating:
			'app_terminating';
		default:
			'other:${e.type}';
		}
	}

	static function assertSequence(label:String, actual:Array<String>, expected:Array<String>) {
		if( actual.length != expected.length )
			throw '$label: expected ${expected.length} events ($expected), got ${actual.length} ($actual)';
		for( i in 0...expected.length ) {
			if( actual[i] != expected[i] )
				throw '$label: event #$i expected ${expected[i]}, got ${actual[i]} (full=$actual)';
		}
	}

	static function drainAll(?stopOnQuit:Bool = false):{ events:Array<String>, keepRunning:Bool } {
		var seen = [];
		var keepRunning = Sdl.processEvents(event -> {
			seen.push(describe(event));
			return stopOnQuit && event.type == Quit;
		});
		return { events: seen, keepRunning: keepRunning };
	}

	static function assertEmpty(label:String) {
		var extra = drainAll();
		if( extra.events.length != 0 )
			throw '$label: expected empty queue, got ${extra.events}';
	}

	static function main() {
		var fifoPath = Sys.args()[0];
		if( fifoPath == null || fifoPath == "" )
			throw "Expected FIFO path argument";

		if( !hl.Api.isPrimLoaded(Sdl.waitEventTimeout) )
			throw "Expected Sdl.waitEventTimeout native primitive to be loaded";

		// 0. Before Sdl.init(): returns false promptly without blocking.
		var tPre = haxe.Timer.stamp();
		if( Sdl.waitEventTimeout(0) ) throw "Expected false before Sdl.init() with timeout 0";
		if( Sdl.waitEventTimeout(80) ) throw "Expected false before Sdl.init() with finite timeout";
		if( haxe.Timer.stamp() - tPre > 0.25 )
			throw "waitEventTimeout blocked before Sdl.init()";

		Sdl.init();
		// Use a hidden window and isolate the queue from unsolicited backend events
		// (e.g. asynchronous X11 expose/focus) while keeping injected events and poll sentinels intact.
		var window = new Window("WaitEventTimeout test", 160, 100,
			Window.SDL_WINDOWPOS_CENTERED, Window.SDL_WINDOWPOS_CENTERED, Window.SDL_WINDOW_HIDDEN);
		var winId = window.id;
		if( winId == 0 ) throw "Expected non-zero SDL window ID";
		window.title = "probe:isolate-on";
		Sdl.processEvents(_ -> false);

		// 1. Empty queue: zero and negative timeouts return false without blocking.
		var t0 = haxe.Timer.stamp();
		if( Sdl.waitEventTimeout(0) ) throw "Expected false for empty queue with timeout 0";
		if( Sdl.waitEventTimeout(-1) ) throw "Expected false for empty queue with timeout -1";
		if( Sdl.waitEventTimeout(-250) ) throw "Expected false for empty queue with timeout -250";
		var nonBlockingElapsed = haxe.Timer.stamp() - t0;
		if( nonBlockingElapsed > 0.25 )
			throw 'Non-blocking timeouts took unexpectedly long: ${nonBlockingElapsed}s';

		// 2. Empty queue: finite timeout waits and returns false, and does not stall the next poll.
		t0 = haxe.Timer.stamp();
		if( Sdl.waitEventTimeout(80) ) throw "Expected false for empty queue with 80ms timeout";
		var finiteElapsed = haxe.Timer.stamp() - t0;
		if( finiteElapsed < 0.04 || finiteElapsed > 1.5 )
			throw 'Unexpected 80ms timeout duration: ${finiteElapsed}s';

		// Immediately post an event after timeout and verify both a zero-timeout wait
		// and a single processEvents see/deliver it immediately (guards against leftover
		// SDL_EVENT_POLL_SENTINEL stalling the next SDL_PollEvent or zero-timeout check).
		window.title = "probe:queue-expose";
		if( !Sdl.waitEventTimeout(0) ) throw "Expected true on post-timeout waitEventTimeout(0)";
		var afterTimeout = drainAll();
		assertSequence("post-timeout poll", afterTimeout.events, ['window:$winId:${WindowStateChange.Expose}']);
		assertEmpty("post-timeout second poll");

		// Also verify direct processEvents immediately after a timed-out wait without an intervening waitEventTimeout(0).
		if( Sdl.waitEventTimeout(60) ) throw "Expected false for second empty finite timeout";
		window.title = "probe:queue-expose";
		var afterTimeoutDirect = drainAll();
		assertSequence("post-timeout direct poll", afterTimeoutDirect.events, ['window:$winId:${WindowStateChange.Expose}']);
		assertEmpty("post-timeout direct second poll");

		// Unhandled SDL events wake waitEventTimeout and are drained by processEvents so subsequent waits do not spin.
		window.title = "probe:queue-unhandled";
		if( !Sdl.waitEventTimeout(80) ) throw "Expected true for queued unhandled SDL event";
		assertEmpty("unhandled SDL event drained by processEvents");
		if( Sdl.waitEventTimeout(0) ) throw "Expected empty queue after draining unhandled SDL event";

		// 3. Already-queued event with zero timeout stays queued across repeated waits and delivers once.
		window.title = "probe:queue-expose";
		t0 = haxe.Timer.stamp();
		if( !Sdl.waitEventTimeout(0) ) throw "Expected true for already-queued event with timeout 0";
		if( !Sdl.waitEventTimeout(0) ) throw "Expected second waitEventTimeout(0) to still see queued event";
		if( haxe.Timer.stamp() - t0 > 0.25 ) throw "Already-queued zero-timeout wait blocked";
		var queuedZero = drainAll();
		assertSequence("queued zero-timeout", queuedZero.events, ['window:$winId:${WindowStateChange.Expose}']);
		assertEmpty("queued zero-timeout second poll");

		// 4. Already-queued sequence (window + input + quit) with finite timeout returns immediately
		// and preserves FIFO order + single delivery when the handler does not accept Quit.
		window.title = "probe:queue-sequence";
		t0 = haxe.Timer.stamp();
		if( !Sdl.waitEventTimeout(500) ) throw "Expected true for already-queued sequence with 500ms timeout";
		var queuedFiniteElapsed = haxe.Timer.stamp() - t0;
		if( queuedFiniteElapsed > 0.25 )
			throw 'Already-queued 500ms wait took unexpectedly long: ${queuedFiniteElapsed}s';
		var queuedSeq = drainAll(false);
		if( !queuedSeq.keepRunning ) throw "Expected processEvents to return true when Quit handler returns false";
		assertSequence("queued sequence", queuedSeq.events, [
			'window:$winId:${WindowStateChange.Expose}',
			'keydown:$winId:97:4:false',
			'mousedown:$winId:1:19:27',
			'quit'
		]);
		assertEmpty("queued sequence second poll");

		// 5. Early wakeup synchronized on SDL's backend wait path (ppoll/poll/nanosleep):
		// the producer only posts the batch after SDL has checked the empty queue and started waiting.
		window.title = "probe:async-wake-sequence";
		var wokeEarly = Sdl.waitEventTimeout(2000);
		window.title = "probe:verify-early-wake";
		if( !wokeEarly ) throw "Expected early wakeup before 2000ms timeout";
		var asyncSeq = drainAll(false);
		assertSequence("async early wakeup sequence", asyncSeq.events, [
			'window:$winId:${WindowStateChange.Expose}',
			'keydown:$winId:98:5:false',
			'keyup:$winId:98:5',
			'quit'
		]);
		assertEmpty("async early wakeup second poll");

		// 6. Accepted Quit semantics in processEvents remain unchanged after waiting:
		// events after an accepted Quit are skipped except AppTerminating, and the queue is drained.
		window.title = "probe:queue-quit-terminating";
		if( !Sdl.waitEventTimeout(500) ) throw "Expected true for Quit+AppTerminating sequence";
		var quitSeq = drainAll(true);
		if( quitSeq.keepRunning ) throw "Expected processEvents to return false when Quit handler returns true";
		assertSequence("quit + terminating", quitSeq.events, [
			'window:$winId:${WindowStateChange.Expose}',
			'keydown:$winId:99:6:false',
			'quit',
			'app_terminating'
		]);
		assertEmpty("quit + terminating second poll");
		if( Sdl.waitEventTimeout(0) ) throw "Expected empty queue after draining Quit+AppTerminating";

		// 7. FileDialogCallback invoked on the waiting main thread must temporarily clear gc_blocking
		// for Haxe allocations/GC and restore it before SDL_WaitEventTimeout returns.
		var dialogFiles : Array<String> = null;
		Sdl.showOpenFileDialog(files -> {
			window.title = "probe:assert-not-blocking";
			var allocs = [for( i in 0...500 ) 'dialog_$i'];
			if( allocs.length != 500 ) throw "Dialog callback allocation failed";
			hl.Gc.major();
			dialogFiles = files;
		}, window);
		if( !Sdl.waitEventTimeout(500) ) throw "Expected true from wait with main-thread FileDialogCallback";
		window.title = "probe:assert-not-blocking";
		if( dialogFiles == null ) throw "Expected FileDialogCallback to have run inside waitEventTimeout";
		assertSequence("file dialog callback files", dialogFiles, ["/tmp/probe-a.txt", "/tmp/probe-b.txt"]);
		var dialogWakeSeq = drainAll(false);
		assertSequence("file dialog wake event", dialogWakeSeq.events, ['keydown:$winId:102:9:false']);
		assertEmpty("file dialog wake second poll");
		hl.Gc.major();

		// 8. Waiting must not block other HashLink runtime threads or stop-the-world GC.
		// Synchronize the worker on SDL's backend wait hook so GC runs while main is blocked.
		var enteredPath = fifoPath + ".entered";
		window.title = 'probe:fifo-wake:$fifoPath';
		var lock = new Mutex();
		var gcCompleted = false;
		var workerErr : Dynamic = null;
		Thread.create(() -> {
			try {
				var waitDeadline = haxe.Timer.stamp() + 3.0;
				while( !sys.FileSystem.exists(enteredPath) ) {
					if( haxe.Timer.stamp() > waitDeadline )
						throw "Timed out waiting for main thread to enter SDL backend wait";
					Sys.sleep(0.005);
				}
				for( round in 0...3 ) {
					var allocs = [for( i in 0...2000 ) 'wait_gc_${round}_$i'];
					if( allocs.length != 2000 ) throw "Allocation check failed";
					hl.Gc.major();
				}
				lock.acquire();
				gcCompleted = true;
				lock.release();
				var out = File.write(fifoPath, false);
				out.writeString("1");
				out.close();
			} catch( e : Dynamic ) {
				lock.acquire();
				workerErr = e;
				lock.release();
				try {
					var out = File.write(fifoPath, false);
					out.writeString("0");
					out.close();
				} catch( _ : Dynamic ) {}
			}
		});
		t0 = haxe.Timer.stamp();
		var wokeFromGc = Sdl.waitEventTimeout(2000);
		var gcWakeElapsed = haxe.Timer.stamp() - t0;
		lock.acquire();
		var err = workerErr;
		var done = gcCompleted;
		lock.release();
		window.title = "probe:join";
		if( err != null ) throw 'Worker thread error: $err';
		if( !wokeFromGc || !done )
			throw 'Wait blocked worker thread/GC (woke=$wokeFromGc, gcCompleted=$done, elapsed=${gcWakeElapsed}s)';
		if( gcWakeElapsed > 1.2 )
			throw 'Worker GC wakeup took too long: ${gcWakeElapsed}s';
		var gcSeq = drainAll(false);
		assertSequence("worker GC wakeup event", gcSeq.events, ['keydown:$winId:100:7:false']);
		assertEmpty("worker GC wakeup second poll");

		window.destroy();
		Sdl.quit();

		// 9. After Sdl.quit(): returns false promptly without blocking.
		var tPost = haxe.Timer.stamp();
		if( Sdl.waitEventTimeout(0) ) throw "Expected false after Sdl.quit() with timeout 0";
		if( Sdl.waitEventTimeout(80) ) throw "Expected false after Sdl.quit() with finite timeout";
		if( haxe.Timer.stamp() - tPost > 0.25 )
			throw "waitEventTimeout blocked after Sdl.quit()";

		Sys.println("SDL waitEventTimeout tests passed");
	}
}
