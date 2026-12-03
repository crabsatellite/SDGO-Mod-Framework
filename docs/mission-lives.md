# Original mission life limits

[简体中文](mission-lives.zh-CN.md)

Server owners can set a life limit for each original mission difficulty in SDGO Mod Manager. Each rule identifies one difficulty by GameModeID, so a map can have different limits across its difficulties.

![Saving the life limit of one mission difficulty in Manager](mission-lives-manager.webp)

1. Open **原任务生命次数** and select the WorldServer INI for the same server group. Manager reads its mission catalog and stock limits.
2. Select a Battle service that has the Mod installed. Enter a limit of 1–99 for each desired difficulty. Leave an entry blank to use its stock value.
3. Enable the rules and save. Restart the selected Battle service to apply the rules to new missions. Each Battle service uses its own settings.

The Mod applies the limits when the Battle service loads the original mission records. The game handles life consumption, respawns and mission failure. The original SQL rows and client archive remain intact. Disable the rules or clear a difficulty and restart the service to restore that stock limit. Manager saves the rules in the Battle service's local `config.ini`, preserved by official programme updates.

The Battle log reports `mission mode <id>: native lives <old> -> <new>` after the native registry accepts that difficulty. Use Map and Mission Import to configure life limits for imported missions.
