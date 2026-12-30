# Cleanup

Leave no trace after local builds and packaging runs.

Safe to remove:

- `build`
- `dist`
- `installer-smoke`

Do not treat `external` or `tools\vendor` as disposable cleanup targets; those are source or vendored dependencies.

Use the shared cleanup script at `C:\dev_projects\Clean-DevProjects.ps1`.

Run from `C:\dev_projects\Chess`:

```powershell
powershell -ExecutionPolicy Bypass -File C:\dev_projects\Clean-DevProjects.ps1 -Project Chess
powershell -ExecutionPolicy Bypass -File C:\dev_projects\Clean-DevProjects.ps1 -Project Chess -Execute
```
