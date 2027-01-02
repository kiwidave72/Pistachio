# Pistachio Mating

How Pistachio finds out which parts belong together, such as a toolhead and the rail it rides on, and moves them into place. This is the design of 2 January 2027. The first version is [built](#what-is-built), without a window. **From Dave** marks what Dave has asked for. Everything else is **proposed**, except [what is built](#what-is-built) and [what was tested](#tested-on-the-real-files).

## What we want

**From Dave:**

- A resolver that sees, with some degree of accuracy, when a part or a group of parts should align or mate with another, and transforms it into place.
- It looks for common part names, sizes and the part tree.
- Example: it sees that the AntHead CAD is a toolhead, and that it should replace the StealthChanger in the Voron 2.4 model. The big hint is the X linear rail and carriage that they share.
- It finds all possible combinations. When another repository with another toolhead is added, that one is resolved too.
- The user picks from the results what they would like to see in the assembly.
- More mods than toolheads: "skirts, tophats, extruders" and others.
- It does not belong on the build plate. The plate is for preparing prints.
- It has to be "generic enough that we dont have to change code for something different". Downloads from Printables.com will be common.

## The plan in short

- **Look for connectors, not for whole parts that look alike.** A connector is a place where parts are made to meet: a rail block, a hole pattern, a pin in a bushing.
- **Names and the tree find candidates. Shape decides.** In the tested files, the exact position came from shapes. Names only said where to look.
- **The result is a list of all combinations that fit**, each with its reasons. The user picks the ones to see in the assembly (**from Dave**), and only those are saved.
- **Nothing should be written for one product.** A repository that is added later goes through the same steps. The code is not there yet: some [names are fixed in it](#fixed-names-in-the-code).
- **A short description per mod** says what shapes can't: what it is, and what it replaces.
- **It gets its own assembly view.** It is the missing step between the [library](Pistachio-Library.md) and the [digital twin](Pistachio-Twin.md): the twin says which mods are on the printer, and the resolver says where they go.

## What is built

Since 2 January 2027 there is a first version: the service plugin `pistachio_component_resolver` (the name ComponentResolver is **from Dave**), the [assembly view](#in-the-app) that shows what it finds, and a command that prints every combination and [mod](#mods-skirts-top-hats-extruders-docks):

```text
pistachio_cli --resolve <printer.step> [--with <file or folder>]...
```

Both take STEP files, and ZIP files with a STEP file in them. Mods can also be [STL and 3MF files](#stl-and-3mf-files). Without `--with`, it uses the folders of the [library](Pistachio-Library.md). It needs the [STEP plugin](Pistachio-STEP.md), and it moves and saves nothing.

**How it works now:**

1. The STEP plugin measures each part: holes and pins, flat faces, size, volume and number of faces. That takes minutes for a big file, so it is saved in `%LOCALAPPDATA%\Pistachio\ComponentCache`.
2. The place for a toolhead is the rail block that shares the smallest assembly with a toolhead in the printer's file. What is next to the block in that assembly would come off.
3. Files are joined to the block, and then to each other, up to four in a row, until there is a toolhead. A toolhead is a file with a nozzle or a hot end in it.
4. A combination is dropped if the hot end is not at the bottom, or if the nozzle is behind the rail while the toolhead in the printer's file is in front of it.

**Whole printers are left out**, because they take the longest to read and are not what goes on another printer. A file is one if it has at least 1,000 parts, at least five names with "extrusion" or a size such as 2020, and a bed. Their names are in the text of the STEP file, so this takes about a second. The result lists them. The printer that was chosen is always read. So a toolhead that is only in the file of a whole printer is not found.

| Joined by | Rule |
| --- | --- |
| Rail block | The same block is in both files, or four screw holes have its distances, for MGN7 to MGN15, C and H |
| Pins | Three or more in bushings of the same size and distances |
| Screws | Three or more holes in the same pattern, where at least half of the screws go through one side and hold in the other |
| Copied holes | Five or more holes of the same kind, in the same places and facing the same way: this part takes the place of the other one. StealthChanger's XOL backplate copies the Xol carriage like this |

**Level:** **certain** needs two reasons for every joint and no doubt. **Possible** is for what has too few reasons together with a doubt, and for two answers that are as good as each other.

**Result with Voron 2.4, StealthChanger with its 12 backplates, AntHead and [Xol](https://github.com/Armchair-Heavy-Industries/Xol-Toolhead) (`c00b13e`):** 8 combinations, in about a second once the files have been read.

| Combination | Level | Height of the tip |
| --- | --- | --- |
| AntHead on the rail | Certain | 26.9 |
| Xol on the rail | Certain | 28.6 |
| AntHead on its StealthChanger backplate | Certain | 34.2 |
| Xol on its StealthChanger backplate | Certain | 38.9 |
| Xol on the A4T backplate | Certain | 38.9 |
| AntHead on the DragonBurner and the RapidBurner backplate | Possible | 35.1 |
| Xol on the StealthBurner backplate | Possible | 30.4 |

- **Nobody told it which parts to compare**, and Xol was added after the rules for the other three files were written. But Xol did show two mistakes: it has no nozzle in its file, and it was first put on its backplate back to front. Both were fixed with general rules, so Xol is no longer an independent test.
- The first four were drawn and looked at: they are the right way round and in front of the rail. The heights are only as good as the drawings.
- The A4T backplate has the same holes as the one for Xol, and A4T has parts for the Xol carriage. The three possible ones were not checked, and are probably wrong.
- AntHead's adapter for a CNC carriage gives two more possible ones, if it is in the library too: both toolheads on that adapter.
- Six backplates are listed as fitting, without a toolhead for them.

**Result with a real library** of 388 files, from AntHead, StealthChanger, Xol, MadMax, Tophat, DoorBuffer, Pandora's Box, Double Dragon, Dueling Zero, Voron 2.4 and Trident, with all their user mods:

- Reading takes a quarter of an hour or more the first time, and after that a search takes about 10 seconds. The 8 whole printers that are left out are half of the size of everything.
- There are 56 combinations, 27 of them certain. Many are variants of each other, such as AntHead with numbered LEDs, or files that hold the same carriage.
- MadMax was never looked at before, and AntHead and Xol were both found on it. Before the rule about the nozzle behind the rail, Xol was put on the back of MadMax, and called certain.
- Nobody checked these 56 one by one. At least one certain one, Xol on a legacy StealthChanger with a Stealthburner, looks wrong. So **certain** is still not a promise.

**Parts that are left out.** A CAD file often brings things that the printer has already, or several versions of a part in one place. These are not shown, and the assembly view says how many they are:

- its own rail, rail block and piece of beam;
- on a toolchanger, the toolhead's own carriage for the rail, and its pieces of belt;
- in a file that is not a toolhead, parts that fill the same place, such as the clamps for 6 and 9 mm belts. The first one is shown.

**From Dave, 2 January 2027:** with AntHead on the StealthChanger shuttle, "the A/B belts dont align with those of the printer". Measured in the CAD files, the shuttle's belt teeth are on the printer's belts, and the pins of the backplate are within 0.1 mm of the bushings. The belts that were out of line were AntHead's own. Its file has a carriage with pieces of belt, which are right on the rail, but 7 mm too high on the shuttle. The same carriage also holds AntHead's probe mounts, so these are gone too.

**Limits of this version:**

- The printer's A and B belts are one part each, and end in a loop that is made for the carriage in the printer's file. With another carriage, the loop is still shown, and goes through it.
- For a toolhead, all of it has to be in one file. A4T comes as separate parts, so it is not found.
- Only the rail block under the toolhead is used, not the other axes.
- Only screws of about M3 are matched, and M2 for the smallest rails.
- Variants in a file are not separated, and there are no [descriptions of mods](#what-a-mod-declares).
- "May be inside the rail or the frame" compares boxes, so it names parts that do not really touch.
- Mods are only found for the printer itself and for toolheads in the list, and not for what is between them, such as a StealthChanger shuttle.
- Everything is compared again each time. Only the measuring is saved.

### Mods: skirts, top hats, extruders, docks

**From Dave, 2 January 2027:** "we need to do more mod's like skirts, tophats, extruders". A mod changes some parts of the printer or of a toolhead, and any number of them can be used together. There are three ways to find where one goes. They use shapes to find the place. But some [fixed names](#fixed-names-in-the-code) decide which parts are looked at, and under which heading a mod is listed.

**1. It looks like the part that it replaces.** Most mods are a changed copy of the original part. So the part is turned in the 24 ways that keep its axes straight, and moved to where most of its flat sides are on those of the other part.

- The score is the part of the flat area that both have in the same place, and a little more for each hole in the same place. Parts that have nothing to do with each other got 0.67 at most, real ones 0.75 or more. From 1.05 it is **certain**, and from 0.9 **likely**.
- **Another design** has few flat sides in common, such as a honeycomb grille in place of a plain skirt. It still goes in if it takes up at least 60% of the same space, has two or more screw holes in the same places, and 28% of the flat sides. Alone, that is only **possible**.
- **A file can hold several things,** such as the same mod for three sizes of printer. In a file with more than 60 parts, Pistachio looks for two or more parts that fit in the same way, and takes the smallest assembly in the file that has them all. What fits is shown, and the other sizes are left out. Four parts that agree are **certain**.
- What such a set covers on the printer comes off too, such as the screws and the display in the old skirts.
- Only parts of about the same size are compared. Screws, rails, beams, motors, fans, and everything below 800 mm3 never count, because every project has them.
- The other parts in the file come along. In a file with loose parts, each one gets its own place.
- A file of a printer can have several sizes of a part in the same place, such as its skirts. All of them are replaced. If the new part then touches something that stays, it is **possible** and the reason is given: it can be for another size.

**2. It fits on a whole side of the frame.** The frame is found by its straight beams.

- **Top hats:** two ends cut at 45 degrees, just as far apart as the frame is long, and screw holes over the middle of the beams. One side is used four times. The top panel, with its clips, moves up and lies on top.
- **Front:** a ring that is just as wide and high as the front of the frame. The doors move forward by its thickness.
- A file often has a ring or a side for each size of printer. Only the one that fits within 1 mm is used, so the size is found too.

**3. It is screwed into the slot of a beam.** **From Dave, 2 January 2027:** he asked why the ModularDock for the StealthChanger does not fit, and "any extrusion could have screw on mods". Such a part replaces nothing, and a slot has no fixed places, so only the user knows where it goes.

- It is found by two or more holes for M5 screws in a line, on a flat side. On a frame of 15 mm beams they are M3 holes. If the edge of the part then lines up with that of the beam it is **likely**, or else **possible**. It is never certain.
- Pistachio suggests a place: upright like in its file, inside the frame, and not through another beam. The user can choose another beam, the side of it, how many there are and where along it, and can turn it around. On another beam it still points into the printer. Several are spread evenly.
- **Versions:** `Dock.step` has a dock for each of 9 toolheads, and mounts for 2020 and 1515 beams, all in the same place. Parts of about the same size in the same place are versions of each other, and only one is shown. The one that is called after the toolhead goes first. Projects shorten some names, such as SB for Stealthburner, so there is a small list of those. Without a dock for the toolhead, it is the first one in the file.
- What would be inside the beam is left out, and so is what does not touch the rest.
- A file that is made for a beam, and has no place for a rail, is not a toolhead. The dock has parts of toolheads in it, and was first put on a carriage as one.

**Result on the 388 files of the library above,** in the same 10 seconds:

| Goes on | Found |
| --- | --- |
| Voron 2.4 | The Tophat in the 250 size. Both DoorBuffers, for the stock doors and for Clicky-Clack. StealthChanger's front skirt, two side skirts and two fan panels of the Vorlong, which are marked as maybe another size |
| Its Stealthburner | Two front covers |
| AntHead (`v105`) | 64 mods: bodies for other bearings and logos, ducts, hot end mounts, a WristWatch extruder with a filament cutter, a probe mount, toolhead board mounts |
| Xol | 35 mods: 24 hot end mounts, 8 extruder mounts, toolhead board mounts, a carriage |
| Trident, as another printer | The Tophat, two fan panels and two covers for its Stealthburner |

- The Tophat, DoorBuffer, front skirt, an extruder mount on the Xol, and a body and board mount on the AntHead were looked at in the app, and are in the right place. The others were not checked one by one.
- The Voron file was the example while the rules were written. The Trident was not, and needed one more rule: a file with an open door in it does not say where the rest goes.

**With the ModularDock added,** the third way found these for the Voron 2.4. The combinations and the other mods stayed the same:

- The dock with its top mount, under the top front beam, in the version for the toolhead that is shown: six for AntHead next to each other, or four for the Stealthburner or Xol. Also its two crossbar mounts, as separate mods.
- Its two side brackets, on the two upright beams at the back, facing each other.
- A dock from MadMax, toolhead board mounts, flag plates for the Z endstop, umbilical mounts and bed plates. They have the right holes, but some of them are made for something else than a beam. That is why most are only **possible**.
- The docks were looked at in the app, under the top front and the top back beam, for AntHead and Xol, and one side bracket too. The others were not.

**Not found yet:**

- Brackets with only one screw for the beam, or with M3 screws on a 2020 frame.
- What goes on another mod: the links between the docks, the crossbar that the side brackets hold, and the docks with magnets that users made for the ModularDock.

- Parts with another shape and size than what they replace, such as new feet and filters. Those need their screw holes matched, as is done for toolheads.
- Whole new motion parts, such as another gantry.
- The plates with a logo in the sides of the Tophat.

### Fixed names in the code

**From Dave, 2 January 2027:** "we want to make it generic". The resolver should not need a change in the code for a part that it has never seen.

**Today that is only half true.** Shapes decide **where** a part goes. But names in the CAD files decide **what is looked at**, and the words for that are in the code:

| Words in the code | What they are for | What goes wrong with another name |
| --- | --- | --- |
| "nozzle", "hot end" | A file with one is a toolhead | **The toolhead is not found** |
| "extruder", "toolhead", "heat block" and others | Find the toolhead in the printer's file, and with it the rail block that others go on | **No toolhead is found at all** for that printer |
| Screws, inserts, magnets, motors, fans, bearings, pulleys, rails, beams | Bought parts are not compared, and screws come off with the part that they hold | **A printed part with such a word in its name can be skipped.** A bought part without one is compared, which can give a wrong match |
| "belt", "rail", "2020", "extrusion" | [Parts that are left out](#what-is-built) because the printer has them already | They are shown twice, or too much is left out |
| "extrusion", "2020", "bed" | Tell a whole printer | It is read like a mod, which takes minutes |
| **Products:** Sherpa Mini, Orbiter, WWG2, Galileo, Clockwork, Revo, Dragon, Rapido, Klicky, Euclid, Beacon, Carto, EBB, NH36, Stealthburner and others | The heading in the list of mods | It is under another heading, or under **Other parts** |
| **Products:** SB, BB, DB, RB and MiniSB, as short names of toolheads | Show the dock that is made for the toolhead | The first dock in the file is shown |
| **Products:** StealthChanger and Voron, and words such as "mount" | Say nothing when the names of two files are compared. A name that both share is one reason for a match | A combination can get a level that is too high |

**Numbers that are fixed too:**

- The sizes and hole distances of rail blocks, MGN7 to MGN15, C and H. Another kind of rail, such as MGN12 from a brand with other holes, is not found.
- Beams of 15 and 20 mm with M3 and M5 screws.
- Limits such as "60% of the same space" and "28% of the flat sides". They were chosen with the files in this document, so they are not proven for others.

**The plan to make it generic (proposed, not built):**

1. **Words and sizes move to a settings file.** One file has all the words, short names, headings, rail blocks and beams. Pistachio ships it, and the user can add to it, also in another language. A new product then needs a new line and no new version. The limits stay in the code, because one that is wrong breaks everything.
2. **Shape goes first, and a name is only a hint:**

   | Part | How to know it without its name |
   | --- | --- |
   | Nozzle | A small, round part with a cone that ends in a flat tip with a thin hole, at the lowest point of its group |
   | Screw | A round pin with a wider head on the same axis |
   | Nut, insert, bearing, pulley | A small ring around one hole |
   | Rail, beam | The same outline over a long length |
   | Motor | A square block with four holes around a round shaft |
   | Toolhead in the printer's file | What moves with the X rail block and has the nozzle |

   If shape and name disagree, the shape wins, and the disagreement is a doubt that the user sees.
3. **Nothing disappears without a word.** What was skipped, and why, is listed in the panel, with a way to say "this is a toolhead" or "do look at this one". That choice is saved, like a [description of a mod](#what-a-mod-declares).
4. **Headings come from the printer.** A mod gets the heading of the part that it replaces, so a product name is not needed for it.
5. **A test that proves it:** the same library with all names replaced by `Part 1`, `Part 2` and so on has to give the same places. Today it would not, because no toolhead would be found. Each step should bring the two results closer.

Step 1 is the smallest and helps at once. Step 2 is what makes it generic. Steps 3 to 5 follow, but the test of step 5 is best made before step 2, to measure it.

### STL and 3MF files

**From Dave, 2 January 2027:** the resolver has to take the [Cheese Grater stealth skirts](https://www.printables.com/model/834833-voron-24-stealth-skirts-cheese-grater-honeycomb-ve/files), and "downloading and importing files from Printables.com will be a common things". Most downloads there have only STL or 3MF files. How to get them into Pistachio is in [Library](Pistachio-Library.md#downloads-from-printables).

- **The holes and flat sides are found from the triangles,** so the three ways above work for these files too. Holes are only found along the three axes of the file.
- **The file lies as it is printed,** and not as it is used. That does not matter for the first and third way, because every part is turned to all sides. Parts next to each other in one file say nothing about each other, so each one gets its own place.
- **A STEP file comes first.** It says where all its parts go together, so it gives a better answer. STL and 3MF files are only used if there is no STEP file in the same git repository, or in the same folder directly under a plain folder.
- A loose file can be a mod, but not a toolhead. The printer itself has to be a STEP file.
- A part that was drawn at an angle on the plate, such as 45 degrees, is not found.
- If files in different folders have the same name, such as one for each size, the list shows the folder too.

**Result for the Cheese Grater skirts on the Voron 2.4:**

| Download | Result |
| --- | --- |
| The CAD file, 2,359 parts with the sizes 250, 300 and 350 | The whole 250 set in one line, **certain**: 8 parts fit in the same way, and it is exactly where its author drew it. The 300 and 350 sets are left out, because the Voron file is a 250. The four Z idlers in the file are found as mods of their own |
| Ten of its parts as loose STL files | Seven in the right place. Each side fits on the left and on the right, and is shown on both. The panel for the network socket is put in the middle of the back, as a part for a size 300, which is wrong. Two are not found: the front, and the middle of the back |

- The loose files were made from the CAD file and turned, because Printables.com can't be reached from where this was tested. The real STL files were not tried.
- The bottom panel and the belt covers in the same CAD file are not found.
- The 250 set and one loose Voron skirt were looked at in the app, and are in the right place.

**Result for 155 STL files of Voron itself,** without its CAD file: the 250 skirts go to the right place, and those for 300 and 350 are marked as maybe another size. All of it takes less than 3 seconds. Brackets for electronics are found as [screwed to a beam](#mods-skirts-top-hats-extruders-docks). 114 files are listed under **Don't know where these go**, which includes those that are the same as what is on the printer.

Eight 3MF files of StealthChanger could be read, but none of them fits on this printer. So a 3MF file that does fit was not tested.

**The 56 combinations** in the library above stay the same with these rules, and there are more mods. Most are **possible**, and they were not checked one by one.

**If nothing is found,** there is no way yet to put a part in place. **Proposed:** the user clicks two holes or faces that belong together, and that is saved with the assembly. That covers what no rule will ever find.

## Tested on the real files

Done before anything was built, on 2 January 2027 with the STEP files of [Voron-2](https://github.com/VoronDesign/Voron-2) (`fa5d851`), [StealthChanger](https://github.com/DraftShift/StealthChanger) (`2bbd25f`) and [AntHead](https://github.com/PrintersForAnts/AntHead) (`901ba39`). These were small scripts with OpenCASCADE, outside the app. A person chose which connectors to compare, so this tests the matching, not a finished resolver. [What is built](#what-is-built) has the results of the resolver itself.

**Two things in the files differ from the example:**

- **The Voron 2.4 file has no StealthChanger in it.** It has the normal Stealthburner toolhead. The StealthChanger has to be mated to the Voron first, or skipped.
- **The AntHead file has no rail block in it.** It has printed mounts for one, `MGN12_Carriage_Mount` and `MGN9H_Carriage_Mount`, with the matching screw holes. So there is no shared part to find, only a shared hole pattern.

So there are two ways to get an AntHead onto the Voron:

```text
Route 1, AntHead in place of the StealthChanger

  Voron X rail, MGN12H block <-- four screws --> AntHead 2020 carriage, AntHead

Route 2, AntHead as one of the tools of the StealthChanger

  Voron X rail, MGN12H block == the same block --> StealthChanger shuttle
      <-- three pins in bushings --> AntHead backplate <-- three screws --> AntHead
```

Route 1 is what the example asks for, and gives a printer with one fixed toolhead. Route 2 keeps the tool changer. StealthChanger ships a backplate for AntHead, so both are real choices, and the resolver shows both.

| Mate | What matched | Result |
| --- | --- | --- |
| StealthChanger to Voron | Both files hold the same MGN12H block: the same 9 parts, with the same size, volume and number of faces | All 9 parts agree to far below 0.001 mm. The rail was not used for the match, and its height and depth came out the same too |
| AntHead carriage to the rail block | Four M3 holes in a 20 x 20 mm square, and two flat faces | Both faces give the same depth |
| Backplate to shuttle | Three 4 mm pins and three bushings with a 4 mm hole | The two StealthChanger files already share an origin. The pins are 0.1 mm off the middle of the bushings, all three to the same side |
| AntHead to backplate | Three M3 holes: two 25 mm apart, and one 10.1 mm above the middle | The pattern is the same. The depth comes from one pair of faces only, and a spacer of 4.6 mm in the file could change it |

**Check with the nozzle.** The nozzle was not used for any match, so it shows if the result makes sense:

| Toolhead on the Voron | X | Y | Height of the tip |
| --- | --- | --- | --- |
| Stealthburner, as in the Voron file | 127.0 | 131.0 | 26.9 |
| AntHead, route 1 | 127.0 | 130.8, or 130.4 in the built version | 26.9 |
| AntHead, route 2 | 127.0 | 126.0 | 34.2 |

Route 1 puts the AntHead nozzle where the Stealthburner's was. The built version puts the mount on the raised pads of the block, where the screws are, and not on the lower face between them. Route 2 is 7 mm higher and 5 mm further forward, which is build height and bed size that the [printer profile](Pistachio-Twin.md#from-the-twin-to-a-printer-profile) would need to know. It rests on the one depth that is not confirmed.

**What the tests teach:**

- **Names are often useless.** The shared rail block is made of `PRODUCT_NAME_1` to `PRODUCT_NAME_9`. Other names are `SF`, `(Unsaved)` and `=>[0:1:1:16]`. But its parent is called `MGN12H` in both files, and that is a strong hint.
- **Screws prove nothing.** The only shapes that AntHead shares with the other files are screws and threaded inserts.
- **A single pattern can lie.** The 2510 fan in the AntHead file also has holes in a 20 x 20 mm square.
- **Symmetry leaves a choice.** The four holes fit in four turns of 90 degrees. Only one has the nozzle pointing down.
- **Sizes separate lookalikes.** The MGN9H mount is almost the same part as the MGN12 mount, but its holes are 16 x 15 mm, so it does not match. The Voron also has six MGN9H blocks, which are not on the X axis beam.
- **A file holds choices, not one machine.** AntHead has 30 main bodies in the same place, for three hot end lengths, two extruders, and four logos or none. One of them has to be picked.
- **Collisions help to pick.** In route 1, one of the two toolhead board mounts overlaps the X extrusion by almost 5 mm, and the other one clears it. This used bounding boxes only.

## Words

| Word | Meaning |
| --- | --- |
| **Group** | A part with everything in it, such as the whole toolhead. It moves as one |
| **Connector** | A place on a group made to meet another: its kind, size, position, and the direction it faces |
| **Mate** | Two connectors that belong together, with the transform that joins them |
| **Role** | What a group does: toolhead, carriage, shuttle, rail, dock |
| **Route** | One mate, or a chain of them, from the new group to the printer |

Kinds of connector to start with:

| Connector | Measured as | What it fixes |
| --- | --- | --- |
| Rail block | Size (MGN9C, MGN9H, MGN12C, MGN12H) from its shape | Everything, but it slides along its rail |
| Hole pattern | Hole sizes, distances, and the flat face around them | Everything, but it can be symmetric |
| Pins in bushings | Diameters and distances | Everything but the depth, which needs a stop |
| Extrusion | Profile (2020), and the length | Everything but the place along it |
| The same part in both groups | Shape of the part | Everything, if the part has no symmetry |

## How it finds a match

1. **Describe every part once**, and save that with the [saved copy](Pistachio-STEP.md#saved-copies) of the file: size, volume, number of faces, holes and pins with their axes, flat faces.
2. **Put fasteners aside.** Screws, nuts, inserts, magnets and shims never start a match. They do help to recognise a hole.
3. **Find connectors**, from shapes, and from names such as `MGN12`, `2020` and `M3`.
4. **Guess the role** of each group: from its [description](#what-a-mod-declares), or else from names in the tree (`Toolhead`, `X Carriage`, `Shuttle`) and what is in it. A group with a nozzle, a hot end and fans is a toolhead.
5. **Pair connectors** of the same kind and size, one from each group. This is where most wrong pairs drop out.
6. **Compute the transform** for each pair, including every turn that its symmetry allows.
7. **Check each result** with things that were not used to find it: a second connector, the nozzle direction, belts, collisions.
8. **Follow the chains**, such as rail, shuttle, backplate, toolhead, through everything in the library.
9. **List every route that fits**, the best first, each with its reasons. See [All combinations](#all-combinations).

The names in the tree set the order in which pairs are tried. In this design, a bad name makes the search slower, and does not hide a match. In what is built, [it can hide one](#fixed-names-in-the-code).

**What each hint is good for:**

| Hint | Use | Weak because |
| --- | --- | --- |
| Name of the part | Finds candidates, roles and sizes | Free text, often generated by the CAD program, other languages |
| Path in the tree | Tells the X block from the six on the other axes, and shows what belongs to a group | Every author builds the tree differently |
| Size and shape | Proves that it is the same part | Another brand or an older version of the same rail block is a slightly different shape |
| Hole pattern | Works between parts that are not alike at all | Common patterns, symmetry |
| Name of the repository and file | `Backplates/Anthead.step` in StealthChanger names the other side | Only there if the author thought of it |

## All combinations

**From Dave:** all possible combinations, also with toolheads from repositories that are added later.

All groups and their connectors form a map: each group is a point, and each mate is a line between two of them. A combination is a path through the map, from the printer to a toolhead. With the three tested repositories:

```text
Voron X rail block --+-- Stealthburner                          (as in the file)
                     +-- AntHead                                (route 1)
                     +-- StealthChanger shuttle
                            +-- AntHead backplate -- AntHead    (route 2)
                            +-- other backplates -- their toolheads, when
                                                    their repository is added
```

**When a repository is added, or changes after a pull:**

1. Its CAD files are read and described in the background, with progress and **Cancel**. The user can leave out folders, because reading a big assembly takes minutes.
2. Its connectors are compared with those of everything else in the library, and not only with the printer. So a new toolhead is also found to fit an old backplate, and a new backplate an old toolhead.
3. New combinations are added to the list, with a notice such as "A4T fits in 2 ways". The assembly on the screen does not change.

Mates that were found before stay. Only the new or changed groups are compared, so adding the tenth repository takes little longer than the second.

**Keeping the list readable.** All combinations can be a lot: the AntHead file alone has 30 main bodies.

- **One line for each way to connect**, such as "AntHead on StealthChanger". The variants (hot end length, logo, extruder) are choices inside that line, and are not multiplied with each other.
- **Grouped by toolhead**, with a filter for the repository, the role and the confidence level.
- **Impossible ones are left out**, such as two toolheads on the same block. They can be shown with the reason.
- **A tool changer takes several toolheads.** Each tool is picked separately, so four tools are four choices and not every mix of them.
- **A missing piece is named.** The StealthChanger backplates show which toolheads would fit, such as `A4T` and `XOL`, before their repository is there: "Add its repository to see it".

**The limit:** a toolhead is found if it has a connector of a [known kind](#words), with real holes or parts in its CAD file. If it has something new, such as a magnetic coupling, the user picks the faces once. That is saved as a description, and the next file with the same connector is found.

## Confidence and accuracy

These are two different questions, and are shown apart:

- **Confidence:** is this the right mate?
- **Accuracy:** if it is, how well do the two sides line up, in millimetres?

A wrong mate can line up perfectly, as the fan shows.

**Confidence is a level with reasons, not a percentage.** A number like "87 %" would be made up until there are enough solved examples to measure it.

| Level | Needed | What the app does |
| --- | --- | --- |
| **Certain** | The same connector or a declared one, **and** two independent checks, **and** no second answer | Offers it as the answer, ready to accept |
| **Likely** | A matching connector and one independent check, or several possible variants | Shows the choices side by side |
| **Possible** | Names or sizes only, or a symmetry that is not solved | A hint in the list. Nothing moves until the user picks it |
| Rejected | The two groups overlap where they may not, or sizes differ | Shown only if the user asks why |

From the tests, StealthChanger to Voron would be **certain**. AntHead to the rail block would be **certain** for the position, and **likely** for which variant. AntHead to the backplate would be **likely**, because of the one depth.

To order the results in a level, each check adds points, with the same shape counting most and a name least. The points are not shown as a chance of being right. The weights need to be tuned on solved examples, see [Order of work](#order-of-work).

**What accuracy can we claim?**

| Source | Expected | Based on |
| --- | --- | --- |
| The same part in two STEP files | Below 0.001 mm | Tested, one pair |
| Hole patterns in STEP files | About 0.01 mm between the sides, and up to the 0.1 mm play that designers leave | Tested, three pairs |
| STL files | Within 0.06 mm for parts that are a copy of the original. Two flat sides only count as the same below that | The skirts of the Voron, as STL files |

This is how well the **drawings** line up. A printed part differs by a tenth of a millimetre or more, and the real offsets of a toolhead are still [measured on the printer](Pistachio-Twin.md#from-the-twin-to-a-printer-profile). How often the resolver picks the right mate is **not known**. Three repositories are too few to say.

## What a mod declares

Shapes can show that something fits. They can't say that it should replace what is there. A short file says that once for each mod, and is the description that the [twin needs as well](Pistachio-Twin.md#managing-mods):

```json
{
  "header": { "type": "mating", "name": "AntHead", "version": 1 },
  "source": { "url": "https://github.com/PrintersForAnts/AntHead", "commit": "901ba39" },
  "groups": [
    {
      "id": "anthead-2020",
      "file": "CAD/AntHead_Assembly v105.zip",
      "role": "toolhead",
      "connectors": [
        {
          "id": "x-block",
          "kind": "holePattern",
          "fits": "MGN12H",
          "part": "2020_Anthead_Carriage_Assembly/MGN12_Carriage_Mount"
        },
        {
          "id": "three-screws",
          "kind": "holePattern",
          "fits": "anthead-screws",
          "part": "2020_Anthead_Carriage_Assembly/AntHead_Carriage_Front_Plate"
        }
      ],
      "variants": { "hotendLength": [ "SF", "HF", "UHF" ], "logo": [ "Voron", "Micron" ] },
      "replaces": [ { "on": "x-block", "roles": [ "toolhead", "carriage", "shuttle" ] } ]
    }
  ]
}
```

- **`fits` is a shared name**, such as `MGN12H` or `stealthchanger-v1.1`. Two mods that never heard of each other mate because both use it. StealthChanger V1.1 does not fit older versions, so the version is part of the name.
- **`replaces` uses roles, not file names.** So the AntHead also replaces a toolhead that nobody had thought of.
- **What is replaced:** everything that rides on the block goes, and the block and its rail stay. In the Voron file that is 122 of the 131 parts under `X Carriage`. They are switched off, and never deleted. Belts are never switched off without asking.
- **Where the files are:** repositories are [read only](Pistachio-Library.md#what-is-built), so the descriptions are kept by Pistachio. We ship a few, and the user can add more. An author could put one in the repository, and it would be found there.
- **It is optional.** Without one, the resolver still finds what fits, and asks what should be replaced. The answer can be saved as a new description.
- **It is not trusted blindly.** The holes are still measured, and a description that does not fit its files is reported.

## The transform

- A connector has a **frame**: a point, the direction it faces, and a direction for the turn. For four holes, that is the middle of the square on the contact face, pointing out of the part.
- `transform = target frame x half turn x inverse of the part's frame`. The half turn is there because the two faces look at each other.
- For holes, pins and shared parts, the best fit over all points is used, and the largest distance that is left is the accuracy shown.
- **Only moves and turns, never scaling or mirroring.** If only a mirrored fit works, it is the wrong part.
- It is computed in the coordinates of the file, in double precision. Pistachio [moves STEP and 3MF files to their middle](Pistachio-STEP.md#opening-step-files), so `originInFile` has to be added back.
- A chain multiplies its transforms. The accuracies add up, so a long chain is less exact.
- **A rail mate can slide.** The block may move along X between the limits of the rail. The position in the file is only where the author left it. This is the joint that the [twin](Pistachio-Twin.md#why-openusd-fits) needs for its axes.

## What is saved

**Built** (**from Dave**, 2 January 2027: "we also need a way to load and save the assembly json file"): an assembly has a file of its own, `<name>.assembly.json`. A workspace does not change.

- **Open...**, **Save** and **Save as...** are at the top of the assembly panel. **File** has **Open Assembly...** and **Save Assembly As...**. **Load** in the ribbon opens such a file too.
- **Only what is kept is saved**: the printer, one toolhead with everything between, the mods that are kept with their places on the beams, and the parts that the user has hidden or shown. The CAD files themselves are not in it.
- **It opens without a search**, so it takes as long as reading its CAD files. The wall then has only what is in the file. **Find what else fits** looks through the library as usual, and what was saved stays chosen.
- **Hidden parts stay hidden** when another toolhead or mod is picked, until another printer or assembly is opened.

| In the file | Why |
| --- | --- |
| `files`: the full path, the path from the folder of the JSON file, the repository with the path in it, and the hash | To find them on another computer. They are tried in that order |
| `printer`: its file, and the parts that come off it | A part is known by its name, the name of what it is in, and its place, because its [number](Pistachio-STEP.md#saved-copies) can change with the reader |
| `toolhead`: every mate, with its position and axes | To put it in place without the resolver |
| The confidence, accuracy, reasons and doubts | To see later why it is there |
| `mods` and `beams`: the same for mods, with beam, side, how many and how far along | To change them without a search |
| `visibility`: parts that the user has hidden or shown | Everything else follows from the toolhead and the mods |

- **A file that can't be found** is left out, and the panel names it. Then **Save** asks for a new name, so that nothing in the old file is lost. Without the printer, nothing is opened.
- **A file that has changed** since it was saved has another hash. It is shown in the same place, and the panel asks the user to check it.
- A file that is damaged, from a newer version or not an assembly gives a message, and what was open stays.

**Not built:** the commit of each repository, who decided a mate, and opening the last assembly when Pistachio starts. It still starts with the last printer. There is no question about unsaved changes. Nothing is checked again when a repository is updated. When the [twin](Pistachio-Twin.md) exists, the same facts go into its layers.

## In the app

**Built:** the assembly view, next to the plates and not on one (**from Dave**). It has no bed, no Arrange and no slicing, and it changes nothing in the workspace.

- **Getting there:** the buttons **Plates**, **Toolpath** and **Assembly** at the top of the 3D view, the same three in the **Views** menu, or Ctrl+1, Ctrl+2 and Ctrl+3. Every view keeps what it was showing. See [Switching views](Pistachio-Core.md#switching-between-one-plate-and-all-plates).
- **The printer** is a STEP file, or a ZIP file with one in it. It is picked from a list of such files in the [library](Pistachio-Library.md), or with **Browse...**. Pistachio remembers it, and opens it again the next time that the assembly view is opened.
- **The layout** is version 4C of the nine that were drawn (**from Dave**, 2 January 2027: "Let's do 4C"). On the left is a wall of pictures, on the right the 3D view with the details under it. The right edge of the wall can be dragged. **Views > Assembly Panel** hides and shows the wall and the details.
- **The wall** (**from Dave**: everything that fits, and the user picks) fills by itself once the printer is open. It has a row for each place: the toolheads, then what goes on the picked toolhead, such as extruders, and then what goes on the printer, such as doors, docks and skirts. A row with more pictures than fit has **Show all**. What is picked is always shown.
- **Pointing at a picture** shows that part on the printer and zooms in on it. The details then say **Only looking**. When the pointer leaves, everything goes back to what it was, also the camera. Nothing is picked or saved by pointing. From one toolhead to another the camera stays, to compare them.
- **A click keeps it**, and the picture gets a blue line around it. Another click takes a mod off. Any number of mods can be kept, but a mod takes off another that is in the same place. Those for the printer stay when another toolhead is picked, and those for a toolhead are only in the wall with that toolhead.
- **Each toolhead has one picture**. **How it connects**, in the details, lists the ways to put it on the printer, the best first. **In the printer's file** brings back the toolhead that the printer came with.
- **The details** give the files that it is made of, the reasons and doubts, how much higher or lower the nozzle is than the toolhead in the printer's file, and which parts may touch the rail or frame. For a mod they say what it is in place of, and why it should fit.
- **On the printer** lists everything that is kept. A click on a small picture zooms in on it, and **Take off** removes it.
- **A mod that is screwed to a beam**, such as a tool dock, has **Beam**, **Side**, **How many**, **Move along** and **Turn around** in its details. While it is looked at, only the doors and panels on the outside of the frame are left out, so that the mod itself can be seen.
- **This part** and **Whole printer**, at the top of the 3D view, zoom in and out.
- **Don't know where these go**, at the bottom of the wall, lists the files for which nothing was found. That does not mean that they don't fit in real life.
- **Parts that come off the printer** are in the details of a toolhead. They are hidden, and a tickbox shows each of them again.
- **Fits, but its toolhead is missing** lists files such as a StealthChanger backplate for a toolhead that is not in the library. **Look again** is for after a repository was added.
- **Look inside** leaves out everything between the camera and the toolhead, such as the door. It has no effect while a door, a skirt or something else on the outside is looked at. **Colors from the CAD files** can be switched off, and then every file has one color of its own.
- **Clicking a part** in the 3D view selects it, gives its name and what it is in, and can hide it. Dragging turns the printer, also when the drag starts on a part.

- **Look in** has a tickbox for each repository or folder with parts in it (**from Dave**), and the number of those files. Pistachio remembers what is not ticked. A change starts the search again, also while it is busy, and what was read is kept.

**The pictures** are made by Pistachio, one at a time, when they are on screen for the first time. For that it has to read the triangles of every file, which can take minutes for a large one. Anything else that the user does goes first, after the file that it is reading. Until then the picture is an icon, and pointing at it works, but waits for its file. The pictures are kept in `%LOCALAPPDATA%\Pistachio\AssemblyPictures`, and a picture is made again when one of its files has changed. That folder can be deleted at any time. A mod is shown on its toolhead, or on the printer as it is in its file, from the side where it is. Mods of a toolhead are orange in their pictures, because most are inside it.

The first time takes minutes for the printer, because a whole printer has to be read twice: once for its triangles, and once for its holes and pins. Both are kept on disk. **Stop** ends the search after the file that it is reading, and the next search goes on from there. The time that is left is an estimate from the size of the files that are not read yet.

**Proposed, not built:**

- **Add to assembly...** on a file in the library, which shows only the combinations with that file.
- **Compare:** two combinations next to each other, or a line to drag between them, as in layouts 3 and 5. Pointing from one picture to the next is the way to compare now.
- **Accept**, **Pick the faces myself** and **Reject**. Picking by hand uses the same connectors and is the way out when the resolver is wrong.
- **To the plate:** the printed parts of an accepted mod can be sent to a build plate. There they are normal parts again, laid flat, and their place in the assembly is not used.

## In the code

| Part | What it does |
| --- | --- |
| `domain::v1::Connector`, `Mate`, `Assembly` | Plain data, without OpenCASCADE types |
| `ports::IComponentResolver` | **Built.** Takes the printer and the files, returns every combination and mod with level, reasons and transform. Changes nothing |
| Mate index | The groups, connectors and mates that were found, saved next to the library, so that only new files are compared |
| `ports::IComponentFeatureReader` | **Built.** Holes, pins, flat faces and shape of each nested part. `pistachio_step` fills it from true faces |
| `resolver::readMeshFeatures()` | **Built**, in the resolver plugin. The same from the triangles of STL and 3MF files |
| `pistachio_component_resolver` | **Built.** Service plugin with the resolver, so that it also runs from `pistachio_cli` and in tests |
| `resolver::isWholePrinter()` | **Built**, in the resolver plugin. Tells a printer from a toolhead by the names in its file |
| Words, rail blocks and beams | In the code. To be a settings file, see [Fixed names in the code](#fixed-names-in-the-code) |
| `resolver::findMods()`, `lookAlikes()`, `mountOnTop()`, `mountsOnFront()`, `mountsOnBeam()` | **Built**, in the resolver plugin. The [three ways](#mods-skirts-top-hats-extruders-docks) to find a mod |
| `ports::placeOnBeam()`, `moveToBeam()` | **Built**, in `BeamPlaces.h`. Where a part is for the beam, side, number and shift that the user chose |
| `ports::IAssemblyService` | **Built**, in `pistachio_application`. Reads the files in the background, asks the resolver, and has what is shown: the meshes, where they are, and what is hidden |
| `AssemblyPanel`, `AssemblyPictures`, `AssemblyGLRender` | **Built**, in `pistachio_application_ui`. The wall with the details, the small pictures, and the 3D view |
| `adapters::StepArchive` | **Built**, in the core. Finds the files for the resolver in a folder, also STEP files in ZIP files, and unpacks those |

## What is missing

| Part | Today | Needed |
| --- | --- | --- |
| [STEP reader](Pistachio-STEP.md#opening-step-files) | The place of each nested part is built, as `MeshPart::placement`. [Extracting](Pistachio-Library.md#extracting-nested-parts) also finds the same shape in one file | The same shape in two different files, where rounding can differ |
| Faces | **Built** for the resolver: flat faces and cylinders with position, axis and radius | The rest of [step 2 of the curves plan](Pistachio-STEP.md#steps) |
| Nested parts | Can be hidden. [Components](Pistachio-Core.md#components) can be moved one by one | Move a group of them together. Can stay inside the assembly view |
| `Transform` | Three angles in degrees, and floats | A quaternion in double precision for mates |
| Identity of a part | Hash of the file, or its path | [Repository, path and commit](Pistachio-Library.md#knowing-that-it-is-the-same-part-proposed), and the path inside the file |
| Zip files | Read by the resolver and the assembly view, not by the library | The Voron 2.4 and the AntHead assembly only come as STEP files in zip files |
| Collision check | Boxes, against the rail and beam near the toolhead | Triangles. [Manifold](Pistachio-Manifold.md) needs the outline of a toolhead too |
| Assembly view | **Built**, to look at combinations | Accepting, saving and picking faces by hand |
| Descriptions of mods | None | A few written by us, to start with |

**Size:** comparing all parts with all others is not a problem, as the shape comparison of five files with about 1,800 parts took seconds. Reading is the slow part: these tests needed several minutes for the Voron and the AntHead file. So the description of the parts has to be saved.

## Order of work

1. **Built: holes, pins and flat faces from the STEP reader**, saved in a cache. Also needed for better curves.
2. **Built: resolver without a window.** `pistachio_cli --resolve` prints every combination, also the chains.
3. **Solved examples:** the mates in this document first, then StealthChanger's other backplates, which each name the toolhead they fit, and pairs that must **not** match. Counting right and wrong answers gives the first honest number for how often it is right.
4. **Descriptions** for Voron 2.4, StealthChanger and AntHead, with roles, variants and what is replaced.
5. **An index** of the library, so that a repository that is added later is compared by itself. Chains are built.
6. **Assembly view.** **Built** with the list. Still to do: accepting, saving and picking by hand. Then saving to the twin, and values for the printer profile.
7. **Built: STL and 3MF files**, with holes found from triangles.
8. **No fixed names in the code:** a settings file first, and then shapes in place of names. See [the plan](#fixed-names-in-the-code).

Dave asked for the assembly view before steps 3 to 5, on 2 January 2027.

## Open questions

- Dave's Voron 2.4 model with a StealthChanger: is there a file of that, or is it built from the separate ones? The file in the Voron repository does not have one.
- Is the assembly file a step on the way to OpenUSD, or do we wait for the twin?
- Who writes the descriptions of mods? The same question is open for the [twin](Pistachio-Twin.md#open-questions).
- What should the assembly view be called? It is **Assembly** for now.

### Answered

| Question | Answer |
| --- | --- |
| Should AntHead replace the StealthChanger, or be mounted on it? | Both. All possible combinations are found, and the user picks what to see in the assembly (**from Dave**) |
