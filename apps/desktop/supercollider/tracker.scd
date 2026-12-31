// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
//
// Plays a Tracker project's .pti instruments in SuperDirt, by the Tracker's
// rules. Run this file once SuperDirt is running (or put its line at the end of
// your SuperDirt startup). The desktop app then says which instruments to load.
//
// How: SuperDirt asks every orbit's `diversion` function first about a note. Ours
// turns a note whose `s` is a project instrument into one for the synth below
// (its settings, unless the pattern has its own) and leaves the others alone.
// SuperDirt then plays it as any synth, with its effects after it. So a project's
// kick also wins over a sample folder called kick.
(
var set = ~tcInstruments ?? { IdentityDictionary.new };  // name -> instrument; kept when this runs again
var turn, before, noteFor, read, load;  // variables: inside a SuperDirt event ~names are the event's
var server = ~dirt.server;
var channels = ~dirt.numChannels;
var longest = 60;  // seconds a loop without an end can last

// ---- the sound --------------------------------------------------------------

[1, 2].do { |ch|
	SynthDef("tcInstrument" ++ ch, { |out, tcBuf, tcStart, tcLoop1, tcLoop2, tcEnd, tcMode, tcRev, tcRate = 1,
		tcHeld = 1, tcGain = 1, tcDelay, tcAttack, tcHold, tcDecay, tcSustain = 1, tcRelease,
		tcFilter, tcCutoff = 1000, tcQ = 0.7, pan|
		var played = Sweep.ar(0, tcRate * BufSampleRate.ir(tcBuf));  // frames since the start
		// where a loop turns: played forwards it runs to loop2, backwards to loop1
		var bend = Select.kr(tcRev, [tcLoop2 - tcStart, tcEnd - tcLoop1]);
		var length = (tcLoop2 - tcLoop1).max(1);
		var past = played - bend;
		var wrapped = past.wrap(0, length), folded = past.fold(0, length);
		// 1 forward, 2 backward, 3 ping-pong (reversed: the same, mirrored)
		var loop = Select.ar(tcMode.clip(1, 3) - 1, [
			Select.ar(tcRev, [tcLoop1 + wrapped, tcLoop2 - wrapped]),
			Select.ar(tcRev, [tcLoop2 - wrapped, tcLoop1 + wrapped]),
			Select.ar(tcRev, [tcLoop2 - folded, tcLoop1 + folded])
		]);
		var straight = Select.ar(tcRev, [tcStart + played, tcEnd - 1 - played]);
		var looping = (tcMode > 0) * (past >= 0);
		var frame = Select.ar(looping, [straight, loop]);
		var on = (tcMode > 0).max(played < (tcEnd - tcStart));
		var gate = Sweep.kr(0, 1) < tcHeld;
		var env = EnvGen.ar(Env([0, 0, 1, 1, tcSustain, 0], [tcDelay, tcAttack, tcHold, tcDecay, tcRelease], \lin, 4), gate);
		var sig = BufRd.ar(ch, tcBuf, frame, 0, 4) * on;
		var freq = tcCutoff.clip(20, SampleRate.ir * 0.45);
		sig = Select.ar(tcFilter, [sig, BLowPass.ar(sig, freq, tcQ.reciprocal), BHiPass.ar(sig, freq, tcQ.reciprocal),
			BPF.ar(sig, freq, tcQ.reciprocal) * tcQ]);
		sig = sig * env * tcGain;
		Out.ar(out, if(\DirtPan.asClass.notNil) { \DirtPan.asClass.ar(sig, channels, pan) } { Pan2.ar(sig.asArray.sum, pan) });
	}).add;
};

// ---- a note -------------------------------------------------------------------

// The synth's arguments for one note. note: what the pattern gave (nil if it
// didn't): n note speed begin end legato sustain attack release filtered; and
// delta, the event's length in seconds. Same rules as tidal/core/mapping.cpp.
noteFor = { |ins, note|
	var speed = note[\speed] ? 1, n = note[\n] ? 0;
	var mode = ins[\mode], sliced = ins[\slices].size > 0;
	var beat = mode == 5;  // Beat Slice: always the slice's own pitch
	var start = ins[\start], end = ins[\end], loop1 = ins[\loop1], loop2 = ins[\loop2];
	var semis = 0, rate, seconds, held, attack, release, rest, total, i, a, b;
	if(speed == 0) { nil } {
		if(beat.not) { semis = (note[\note] ? 0) + if(sliced) { 0 } { n } + (12 * speed.abs.log2) };
		rate = (semis.clip(-60, 60) + ins[\tune]).midiratio;
		if(sliced) {
			i = n.floor.asInteger mod: ins[\slices].size;
			start = ins[\slices][i];
			end = if(ins[\through] == 1) { ins[\frames] } { ins[\slices][i + 1] ? ins[\frames] };
		};
		if((mode < 4) and: { note[\begin].notNil or: { note[\end].notNil } }) {
			a = (note[\begin] ? (start / ins[\frames])).clip(0, 1);
			b = (note[\end] ? (end / ins[\frames])).clip(0, 1);
			start = min(a, b) * ins[\frames];
			end = max(a, b) * ins[\frames];
			loop1 = loop1.clip(start, end);
			loop2 = loop2.clip(start, end);
		};
		if(mode > 3 or: { loop2 <= loop1 }) { mode = 0 };
		// one-shots and slices play out, loops last as long as the event
		seconds = if(mode == 0) { (end - start).max(0) / (ins[\rate] * rate) } { longest };
		held = case
			{ note[\legato].notNil } { note[\delta] * note[\legato] }
			{ note[\sustain].notNil } { note[\sustain] }
			{ mode == 0 } { seconds }
			{ note[\delta] };
		// envelope off: the note just stops (a few ms, no click)
		attack = (note[\attack] ? ins[\attack]).max(0.0005);
		release = if(ins[\env] == 1) { note[\release] ? ins[\release] } { 0 }.max(0.003);
		rest = if(ins[\sustain] <= 0) { ins[\delay] + attack + ins[\hold] + ins[\decay] } { longest };
		total = min(held + release, min(seconds, rest));
		if(total <= 0) { nil } {
			(tcBuf: ins[\buffer], tcStart: start, tcLoop1: loop1, tcLoop2: loop2, tcEnd: end, tcMode: mode,
				tcRev: (speed < 0).binaryValue, tcRate: rate, tcHeld: held, tcGain: ins[\gain], tcDelay: ins[\delay],
				tcAttack: attack, tcHold: ins[\hold], tcDecay: ins[\decay], tcSustain: ins[\sustain], tcRelease: release,
				tcFilter: if(note[\filtered] == true) { 0 } { ins[\filter] }, tcCutoff: ins[\cutoff], tcQ: ins[\q],
				total: total, instrument: ("tcInstrument" ++ ins[\channels]).asSymbol)
		}
	}
};

// ---- loading ------------------------------------------------------------------

// settings.txt: "key number ..." lines (source: which .pti it was made from)
read = { |path|
	var d = IdentityDictionary.new, text = File.readAllString(path);
	d[\text] = text;
	d[\slices] = [];
	text.split($\n).do { |l|
		var w = l.split($ ), v;
		if(w.size > 1 and: { w[0] != "source" }) {
			v = w[1..].collect(_.asFloat);
			d[w[0].asSymbol] = if(w[0] == "slices") { v } { v[0] };
		};
	};
	d[\mode] = d[\mode].asInteger;
	d[\channels] = d[\channels].asInteger;
	d[\rate] = 44100;
	if(d[\env] == 0) { d.putPairs([\delay, 0, \attack, 0, \hold, 0, \decay, 0, \sustain, 1, \release, 0]) };
	d
};
~tcInstruments = set;
~tcNote = noteFor;  // for tests/supercollider.py

// Load a mirror folder: only what changed since the last time. What it replaces
// is freed later, when its last notes have ended.
load = { |folder, done|
	Routine {
		var old = set.copy, now = IdentityDictionary.new, stale = List.new;
		File.readAllString(folder +/+ "instruments.txt").split($\n).do { |l|
			var slot = l.split($ )[0], name = l.split($ )[1], ins, was;
			if(name.notNil) {
				ins = try { read.(folder +/+ slot +/+ "settings.txt") };
				was = old[name.asSymbol];
				if(ins.isNil) {
					("tracker.scd: can't read" + name + "in" + folder).warn;
				} {
					if(was.notNil and: { was[\text] == ins[\text] }) {
						now[name.asSymbol] = was;
					} {
						ins[\buffer] = Buffer.read(server, folder +/+ slot +/+ "audio.wav");
						now[name.asSymbol] = ins;
					};
				};
			};
		};
		server.sync;
		old.do { |ins| if(now.includes(ins).not) { stale.add(ins[\buffer]) } };
		set.clear;
		now.keysValuesDo { |k, v| set[k] = v };
		("Tracker project:" + set.size + "instruments from" + folder).postln;
		done.value(set.size);
		(longest + 5).wait;
		stale.do(_.free);
	}.play(SystemClock)
};

OSCdef(\tcLoad, { |msg, time, addr|
	var folder = msg[1].asString;
	if(File.exists(folder +/+ "instruments.txt")) {
		load.(folder, { |count| addr.sendMsg('/tc/loaded', folder, count) });
	} {
		("tracker.scd: SuperCollider can't see" + folder).warn;
	};
}, '/tc/load').fix;

// ---- in SuperDirt -----------------------------------------------------------------

turn = { |dirtEvent|
	var event = currentEnvironment, given = event.keys, ins = set[event[\s]], note, synth;
	if(ins.notNil) {
		note = (delta: event[\delta]);
		// the pattern's own controls, not SuperDirt's defaults behind them (a note
		// without n has n = \none by now)
		[\n, \note, \speed, \begin, \end, \legato, \sustain, \attack, \release].do { |k|
			if(given.includes(k)) {
				if(event[k].isNumber) { note[k] = event[k] };
				event.removeAt(k)
			};
		};
		note[\filtered] = [\cutoff, \hcutoff, \bandf, \djf].any { |k| given.includes(k) };
		synth = noteFor.(ins, note);
		if(synth.isNil) {
			true  // nothing to play: this note is dealt with
		} {
			event[\sustain] = synth.removeAt(\total);
			event[\hash] = event[\s].identityHash;  // cut -1: the same instrument, not any of them
			event[\s] = synth.removeAt(\instrument);
			if(given.includes(\pan).not) { event[\pan] = ins[\pan] };
			synth.keysValuesDo { |k, v| event[k] = v };
			nil  // SuperDirt goes on
		}
	}
};
~dirt.orbits.do { |orbit|
	before = orbit.defaultParentEvent[\diversion];
	if(before.notNil and: { orbit.defaultParentEvent[\tcDiversion] != before }) {
		orbit.defaultParentEvent[\tcBefore] = before;  // someone else's: after ours
	};
	orbit.defaultParentEvent[\tcDiversion] = { |dirtEvent| turn.(dirtEvent) ?? { ~tcBefore.(dirtEvent) } };
	orbit.defaultParentEvent[\diversion] = orbit.defaultParentEvent[\tcDiversion];
};
"Tracker Cycles: ready for a project's instruments".postln;
)
