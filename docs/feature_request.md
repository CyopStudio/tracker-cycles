1. Pages

I want to be able to have multiple tidal files in a project. they will use the same instrument bank. They should be visible as thin tabs at the top of the main screen.

no limit to pages per project

Holding pattern should set soft keys to display the page names

When there's more than 8 pages
Screen 1 <
Screen 2 - Screen 7 Page names
Screen 8 >

2. Midi identities

I will be controlling my hardware rig which has a specific set of synths:
MAM MB33
Behringer TD3  
Tanzbar lite
Dreadbox Nymphes
Korg NTS 1
Novation mono station
Drumbrute Impact

I want to set these up so I can select them by pressing instrument on a midi block

Initially setup should be read from text files in a project folder. future work could create a UI but it's a one off job so better done on a PC in advance.

The text files will define the midi channel(s) for the device (mono station takes separate channels for it's two oscillators)
along with mappings for cc numbers to parameter names. these parameter names should be available in the # list on the midi blocks

The text file will also define presets that comprise a set of cc values that can be sent once when a 'preset' # field is changed.

Additionally, the file will flag an instrument as mono or poly, and specify drum machines as such.

drum machines will have mappings for note numbers to sound e.g.
bd = 0
sn = 1
oh = 4
ch = 6
etc

these can then be used in the s "" patterns

midi blocks should be m1 to m8 not d9 - d16

3. block Templates

There should be a selection of template blocks also read from a text file in the project.

The templates will be defined using instrument slot numbers that will resolve to their names when the template is loaded.

midi template blocks will be included e.g.
stacks for drum machine sequencing

4. lets

Shift>FX2 should open the lets Screen

This will allow blocks of text to be defined that can be reused across dN blocks and across pages too

any valid tidal code should be possible to define.

let blocks should be numbered e.g. let0 let1 etc, but can be optionally renamed using the screen keyboard like comments

shift FX1 should have a lets menu to allow selecting a particular let
