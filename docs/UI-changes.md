*navigation

There needs to be a cursor for inserting in between numbers in a pattern, and inserting/wrapping nodes
Shift>Insert should go all the way to the top of the tree for that block
up and down when at the rrot should move up and down blocks

*Structure

There needs to be possibility for more than one block for the same dN
Insert>(pad(N)) should be used to add a new block for dN above the current one when at the root

*screen buttons

These launch menus for inserting/wrapping functions
F1 $
F2 #
F3 []
F4 <>
F5 {}
F6 ()
F7 |
F8 |+

*other buttons
Note - jump to n pattern section of that block
Instrument - jump to s pattern section of that block
FX1 - menu with all pattern modifiers
FX2 - menu with all FX modifiers
Pattern - evaluate block
Song - menu with all transition functions e.g. jumpMod

*Notes

setcps - can't selct '4' from '130/60/4'
setcps - shift>insert should go to top level and allow navigation to next blocks. up from the first block should get to setcps

on a single number, {} [] etc should automatically insert ""
selecting 'often' etc should allow at least 1 of the menus to list the available selections for replacements

*PolyendTrac_TidalEditor1

text is garbled, all uppercase letters, and puntuation and numbers all wrong

menus are drawing under the main code

menus seem responsive

evaluating mute and hush all work

shift-pad works

*PolyendTrac_TidalEditor2

making an empty slot with shift padN looses the cursor, so  no way to start a new block.

note and sound entry with pads works

should change the note entry now that we have cursor spaces beweeen numbers - a pad entry can just move to the curser space after the inserted note, so no need to hit del at the end

dl N B is always present even with menus

menus draw on top ok now


*PolyendTrac_TidalEditor3

Instrument parameters button needs to be kept free. currently opens comments. that should be shift>file

currently no way to make chords. what do you suggest?

at the lowest level, left and right should make the curser should continue navigating across the code

*PolyendTrac_TidalEditor7

 highlighting works, steps light at the right time, even when editing

 the steps seem to light for too long, e.g. d5 in the test pattern, 2 of the chord steps light at a time, old one doesn't unlight when the next one plays

 status view shows fine although one on the lines extends off the end of the menu box slightly

 bug - Loading a new sample to the tracker's list doesn't add it to the list of available samples in the editor

 feature request - shift arrows should in mini-notation pattern should select a group of numbers to be able to wrap them in [] etc

 *PolyendTrac_TidalEditor8

 highlights work as they should

 status looks ok, could be slightly smaller, or even better would be to replace the info box above the screen buttons with status

 selecting steps now works

feature request - there's currently no way to add something at the front of a mininotation pattern. e.g. I'd like to be able to change
n "0 1 2 3 4 5 6 7"
to
n "0,7,10" +| "0 1 2 3 4 5 6 7"

feature request - cursor should be able to select # etc to change it to |< |+ etc

 *PolyendTrac_TidalEditor9

 status works better here, nice one

operator select and change works well now

place in front works

bug - didn't notice before, but highlighting on d1 and d2 misses some highlights unless d3 is running

feature request - can we lower the brightness of the cursor box and the event highlighting to increase contrast with the white code text

*PolyendTrac_TidalEditor10

this is very good! excellent work

feature request (park for now) - would be good to be able to toggle the cursor info box, tidal title bar, d1-d16 indicators on the left > done through the config menu if possible.

*PolyendTrac_TidalEditor11

typo in project.tidal gives parse error but the text overlaps on the status strip

save and reload works

new project empty editor works

bug - load a new project with samples already loaded, start a new block, select the s pattern numbers, try to enter a sound using wheel or pads > "606-kick doesn't fit here"


*PolyendTrac_TidalEditor12

OK that worked

had one crash, somehow got into a position with an isolated block that had no code and no (empty ...) message. when i evaluated it > nothing to evaluate and system hangs

space and brackets works too



*PolyendTrac_TidalEditor13

changes work well

change request > can we change how | is inserted - if the cursor is in a gap, options should be to wrap the neighboring values in [ | ], or add | between all values in that step. if several notes are selected, automatically wrap [] with | between


*PolyendTrac_TidalEditor14

shift>up and shift>down should navigate between code blocks

left when all the way at the left of the code should move up the tree. right when at the right of the code should move down the tree

when a code block contents is deleted, shouldn't leave ??. should go back to newly created block state

shift>padN makes a code block, but can't navigate away until something is added. up/down should clear the empty block

shift>padN goes to the block, but shift>padN again should create a new dN block. shift>padN>copy should duplicate the selected dN block

status bar at the bottom should be slimmer so more room for code

floating screen buttons should be slimmer too

remove the 'tidal' title bar it takes up space and brings no value

remove the d1-d16 indicators too - the code shows what's there. replace with slim scroll bar

add a way to split the code lines for ease of reading. replace shift>screen4 with ↩ symbol if possible or <CR> if not.

rename project.tidal with the saved project name when it's saved


*PolyendTrac_TidalEditor18

folder importing when lots of things playing - menu won't load with 8 patterns playing, with 6 playing can just open but is sluggish. loading sitar caused audio hangs but eventually loaded


*PolyendTrac_TidalEditor22

very close now!

status bar is slighly too slim, curs off the bottom 4 pixels of the font on the top line

status bar should be same colour as the screen buttons

highlight strip is redundant. can see where the cursor is without it so get rid to keep the screen as dark as possible.

I think I wasn't clear about the left/right behaviour. I want L / R to navigate up / down the tree within the block, but never to move up or down the code blocks themselves. only up/down or shift+Up/Down should

PolyendTracker_Cycles_1.0.0.ptf

First proper play revealed some issues

when there's a few playing patterns, the menu's don't draw. They are open, and pressing the screen buttons either cancels or selects, but the menus aren't visible

creating a new block with shift padN - it doesn't allow creation of a new pattern in the block with Note or Instrument. only Replace works to put new content in a block

We need to refine the cursor. I left Rec free for this as I had a feeling we would need to do this. I think we need 2 modes - a normal cursor that navigates like a text editor would, and the tree navigation that we have now. Rec will toggle the two modes.
Tree mode works like it does now (with some refinement)
Cursor mode will act like a smart text editor. delete will erase to the right. shift delete will backspace. delete/backspace on a function will unwrap. insert will add # or wrap $ depending on position.
I realise this is a big job at this point. I hope we can achieve this without breaking too much

currently no way to edit # gain 1 to be 0.8, wheel goes up in 1s, shift wheel goes up in 10s. can we have a context aware value increment for the wheel?

deleting a playing pattern can leave it playing. need to send silence on delete

critical -- scrollwheel too fast causes audio drops

let's have a short flash highlight of the code block on evaluation

on adding a # or $, cursor should go to the parameters of the function after insertion

I don't like replace wrap unwrap. should be done based on context


#2026-11-22

These notes are for the OG tracker. We should apply the fixes to both the OG and the mini if they apply

When scrolling through multiple dN blocks that have more than a page, the cursor move like you would expect on the way down, but on the way up, the cursor should move up the blocks and only scroll up when it reaches the top of the screen

# screen button when at the end of a block should append the new # function. at the moment it rejects.

copy when on a # block should copy the whole # function

pasting a # block should append it to the end of the dN block. it should only overwrite a block if the cursor is on a # (or equivalent)

starting a new block shouldn't add dN silence. should give an empty block like delete does.

Entering boolean patterns, should use the pads (pad 1 = 0, pad 2 = 1).

time pattern for acid sequencing should allow rests using pad 48 (could also apply to all bool patterns)

highlighting - is it possible to highlight all mininotation patterns as they are played? e.c. acc time slid should all highlight just like n does


#2026-11-27

Need to highlight more than just s "" and n "". should highlight all mininotation.

play on sample loader stopped all playback

need a space before the first $ to put new $ functions


cursor needs to look at the display and navigate properly up and down eve when the line wraps4

line wrapping leads to overlapping characters display sometimes

select numbers and delete should delete the selection

some
