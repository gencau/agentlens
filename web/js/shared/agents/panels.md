# panels.js

Timeline, Topics, Permissions, References and the Maintenance body each fetch a single response on first use. A panel holds its own controller while loading and after a successful render, so repeated selections keep the result. Failure releases the controller and the next selection retries.

Cancellation invalidates that particular controller. Check it before calling the renderer and before showing an error. A late response from a previous open must never build tabs or clear a newer request, even if the underlying fetch is shared and still running. Only a load that rendered fresh content returns true.

Code co-evolution and Permission history manage several requests per selection and have their own stop and resume controls. They expose the same panel, load and cancel functions to the tab strip.
