# RESX fixtures

- `Game.resx` — a real .NET RESX from the maintainer's own project
  (Merelli BattleShip), used with permission as the project owner.
- `TypedAndReferenced.resx` — written with the .NET 10
  `System.Resources.ResXResourceWriter`. It contains a typed
  `System.Drawing.Point` and a `ResXFileRef` to `../refs/linked-icon.ico`.
- `../refs/linked-icon.ico` — extracted from the project-owner `Game.resx`
  with .NET 10 and saved using `System.Drawing.Icon.Save`; the referenced
  payload is therefore not invented.
