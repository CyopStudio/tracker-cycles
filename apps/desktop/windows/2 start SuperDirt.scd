// Starts SuperDirt for Tracker Cycles. Do this each time, before you play:
// click anywhere below and press Ctrl+Enter. "SuperDirt: listening" = ready.
(
s.reboot {
	s.options.numBuffers = 1024 * 256;  // room for all the samples
	s.options.memSize = 8192 * 32;
	s.options.numWireBufs = 128;
	s.options.maxNodes = 1024 * 32;
	s.options.numInputBusChannels = 0;  // no microphone: a headset's other sample rate would stop the start
	s.waitForBoot {
		var ours = ("LOCALAPPDATA".getenv ? "") +/+ "TrackerCycles" +/+ "tracker.scd";
		~dirt.stop;
		~dirt = SuperDirt(2, s);
		~dirt.loadSoundFiles;
		// your own samples: a folder of sample folders. Take the // away and set the path
		// ~dirt.loadSoundFiles("C:/Music/My Samples/*");
		s.sync;
		~dirt.start(57120, 0 ! 12);
		s.sync;
		// a Tracker project's own instruments. The app writes this file when it starts
		if(File.exists(ours)) { ours.load } { "Start Tracker Cycles once, then run this again to hear a project's instruments".postln };
	};
	s.latency = 0.3;
};
)
