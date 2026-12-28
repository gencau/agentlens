# code-evolution-data.js

Folder and globs together define a scope. Rank by the largest observed count for any one file so a recent edit cannot conceal changes since another file was edited. Adding counts would double count shared commits. Keep the most recent edit for comparison, favoring it when counts tie. Only collapse a scope when every file has a complete zero count.
