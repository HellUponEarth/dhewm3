# Savegames and settings that survive

## Writing them

`framework/SafeFile.cpp`. Opening a file for writing the usual way empties it first, so a crash or a power cut in
between leaves nothing. `SafeFile_OpenWrite` collects everything in memory instead. When the file is closed, a thread
writes it to `name.new`, waits until the drive has it, and only then renames it over the old file. The game doesn't wait
for the drive, except when it reads or deletes a file that is still on its way, and when it quits.

A savegame ends in its size and a checksum. The one it replaces is kept in `savegames/backup`. If a savegame is damaged
when it is loaded, the previous one is loaded instead and the player is told. If a savegame can't be written, for example
because the drive is full, the player is told and the old one stays.

Settings end in a comment line. If it is missing, or the file is empty, the newest good backup is used. The checksum of
settings is not looked at, since players may edit them. Deleting `dhewm.cfg` still brings back the standard settings.

`framework/SettingsBackup.cpp` copies the settings into `settings_backups` at each start, if the last session changed
them. To go back to one: F10, Other Options, Settings Backups, or `restoreSettings` in the console.

| Cvar | |
|---|---|
| `com_saveBackups` | 1 = keep the previous version of each savegame |
| `com_settingsBackups` | how many backups of the settings to keep, 100 as standard, 0 = none |

## Adding to a savegame

A savegame of a newer build loads in an older one, as long as both are from savegame version 8 or later. The older build
skips what it doesn't know. For that to stay true:

- Don't raise `INTERNAL_SAVEGAME_VERSION`, and don't change, remove or insert anything in what a `Save` already writes.
- New data goes into a named block at the end of the class's `Save` and `Restore`:

```cpp
// Save
{
	idSaveBlock block( savefile, "heat" );
	savefile->WriteFloat( heat );
}

// Restore
{
	idRestoreBlock block( savefile, "heat" );
	if ( block.Found() ) {
		savefile->ReadFloat( heat );
	}
}
```

- `Found()` is false for savegames from before the block. Leave a sensible value then.
- A block that was in a build others have is as fixed as the rest. More data means one more block, with a new name.
- Systems that belong to the whole game have their blocks beside `wallDamage` in `idGameLocal::SaveGame` and
  `idGameLocal::InitFromSaveGame`, in `game` and in `d3xp`.
- Derive a new class from one that can stand in for it, such as `idAnimatedEntity` or `idMoveable`. An older build makes
  an object of that class instead. A class directly from `idEntity` is missing there.
- An older build drops events it doesn't know.

What doesn't work: if a script changed, the savegame starts its level from the beginning, as it always has.
