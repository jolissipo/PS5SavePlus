# First public beta publication checklist

Do not publish or merge the draft PR until the owner explicitly requests publication.

- Verify all CI checks and physical-console limitations; preserve the catalog URL, payload ID and installed slot.
- Publish v0.2b as the latest downloadable release and verify the public release, ELF, SHA-256 manifest, catalog and icon assets. GitHub excludes prereleases and drafts from the latest release endpoint; the beta designation is in the tag and release notes.
- Verify that the existing catalog resolves to v0.2b and permits an update from v0.1.9a. Existing alpha Dashboard updaters cannot install the beta; use PLDMGR or replace the manual ELF once.
- Only after these checks, archive the ten prior alpha release records as drafts via the official release update API (draft=true). Keep their assets, tags and commits; do not delete or rewrite history. If drafting is unavailable, stop and report rather than deleting assets. Public tags and previously distributed copies may remain accessible.
- Verify the public release listing and latest endpoint again. The release API is a separate manual operation, not part of this automatic publishing workflow.

## Release metadata cleanup (proposed; validate before removal)

- Use PS5Save+ Repository as the catalog display name; preserve the existing catalog URL and payload ID.
- Investigate a combined catalog and icon map served at the same URL (self-referencing icons_url). PLDMGR v0.6.6 source inspection suggests this works, but the documented contract uses a separate icon file. Require tests with the original parsers and console UI before removing the separate icon asset.
- Investigate using the catalog as the updater manifest: add exact ELF byte length, retain SHA-256 and canonical version, validate expected ID, URL/filename and bounded size. Preserve strict parsing, explicit approval, offline recovery and local manifest compatibility. Alpha updaters expect the TXT and require the already documented one-time beta migration. Do not remove public metadata assets before validation.
