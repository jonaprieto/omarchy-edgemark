---
name: edgemark
description: Read, search and write the user's EdgeMark notes (Markdown files in a synced folder) from the command line. Use when asked to look something up in their notes, add a note or a task, list open todos, or see earlier versions of a note.
---

# EdgeMark notes

Notes are Markdown files. A task is a line `- [ ] text`, with an optional `due:2026-11-02` or `due:2026-11-02T15:30`.

```bash
edgemark list [FOLDER] --json          # title, path, folder, modified, tags, encrypted
edgemark search "text" --json
edgemark show "Title or path.md"
edgemark todos --json
echo "body" | edgemark new "Title" [FOLDER]
echo "- [ ] call back due:2026-11-02" | edgemark append "Title"
edgemark history "Title" --json        # versions from git
edgemark history "Title" COMMIT        # print one version
edgemark trash "Title"                 # restorable for 60 days
edgemark sync                          # commit, pull and push now
```

Commands exit 0, or 1 with the reason on standard error. Encrypted notes can't be read here. Ask before trashing notes or running `sync`, which pushes to GitHub.
