# ARJ SFX Fixture

`arj-sfx.exe` was created by the upstream open-source ARJ 3.10 command-line
program using `arj a sample.exe fixture-payload.txt -je -y`. The input is the
project-owned `tests/formats/isz/inputs/fixture-payload.txt`. ARJ's own `l`
command listed the member in the resulting executable. Its SHA-256 is
`2b61e6547f59430e889f1ba5ecb740c23f72644cf3c2f5964a0246b6edbc4e78`.

`arj-sfx-parent.zip` was created from that unchanged executable with 7-Zip
19.00 using `7z a -tzip -mx=0 arj-sfx-parent.zip arj-sfx.exe`. Its SHA-256 is
`486c1ec26427f5ba3fb9e28f4b1b445559997349c1da90c393c6cc8d17cf082a`.

The generator came from the open-source ARJ project, licensed under GPL-2.0.
It is not included in Peare. Its upstream source and license are at
https://sourceforge.net/projects/arj/. The executable is only an inert fixture;
Peare parses its appended ARJ archive and never runs the SFX program.
