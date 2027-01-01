# permission-data.js

Resolve disabled hooks before preparing findings and comparison rows so both views agree for each agent. Keep rules in server order because conflicts, broad grants, broad restrictions and comparisons refer to them by index. Problem files are sorted independently for the file list.

The response types follow the serializers in `agentlens_core/analytics/permissions.cpp` and `agentlens_server/handlers/permissions_handler.cpp`. Return a separate object literal for each report shape so the checker can tell when findings and comparisons are available. A report with no files or no agents only has the file summary.
