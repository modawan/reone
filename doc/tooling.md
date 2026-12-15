# Tooling

## toolkit

toolkit is a GUI application that can be used to preview, extract, edit and create KotOR and TSL resources.

### Features

* Extract BIF, RIM and ERF archives
* Create RIM, ERF or MOD archive from directory
* Preview and export almost every resource type, including 3D models, images and audio files
    * Export TPC as TGA / TXI
    * Export encoded WAV as regular WAV / MP3
* Visually edit 2DA, GFF, TLK, LIP, SSF, NCS and plaintext files
* Decompile NCS to NSS-like pseudocode
* Compose LIP files from text and audio files

## Other Tools (Internal)

* _dataminer_ extracts information from game resources
* _gff2json_ converts GFF resources to JSON: `gff2json input.gff`
* _unerf_ extracts ERF archives: `unerf input.erf`
* _ncsrun_ runs NCS programs without a game context: `ncsrun input.ncs` (a script halts at its first call to a game script routine)

## Other Tools (External)

* Use Notepad++ with [Odyssey++](https://deadlystream.com/files/file/1395-odyssey/) to view and edit NSS files.
* Use [KotorTool](https://deadlystream.com/files/file/280-kotor-tool/) to compile NSS files.
* Use [KotorBlender](https://github.com/seedhartha/kotorblender) to import & export MDL, LYT and PTH files.
