# Local match rules and reconnecting

Use the same player, host and game data on all machines. The paired clients still use two slots. Start claims a controller. Enter claims the keyboard and mouse for one seat. Each player then confirms separately.

In **Play together** or **Host on LAN**, P1 can open Match rules with X on an Xbox controller, Square on a PlayStation controller or R on the keyboard. Move vertically to select a row and horizontally to change it. Confirm with the bottom button or Enter. Cancel with the right face button or Escape. A committed change clears both confirmations. Cancel and accepting the existing values preserve them.

The game reads the host catalog in the background. Presets use the same rules the headless host accepts. The normal two-player shortcut remains a two-win standing match in The Desert. For the installed data the additional presets cover teams, points, team points and a Laser Ball trial. A goal is still to be verified in the last mode. A private two-slot team match proposes opposite teams by name. An external host can already have players on those teams.

After a completed private match, **Play again?** keeps the seats and rules. Release the controls. Each player must confirm again with A, Cross or Enter. P1 can change the rules first. A fresh host starts only after both confirmations. The normal fighter picker still opens unless you started with preset fighters. To leave together, both hold Back or Select. A keyboard player holds Esc.

An interrupted host, a timeout or a win awarded after the other client leaves does not start this flow. The two-seat window checks the local host's clean exit and final status before it closes the old clients. The host keeps status schema 1 and reports `"phase":"stopped"` with `"reason":"match_complete"` for a confirmed score-limit finish. Hosting on LAN and joining another server keep their existing room behavior.

When joining a running match, only P1 selects a listing. Players see the host's advertised mode and occupancy. The discovery packet has no authoritative arena, team or rule summary. The room is rechecked before joining. Two separate joins can still race with someone else.

If only one client leaves, the other stays connected. The missing player can confirm again or use F1 for the left side and F2 for the right side. The parent checks the original server instance and address, game name, mode, compatibility and vacancies before relaunching that client. The count is one when the partner is connected. In a standing match a new connection can watch until the next round. The header distinguishes that state from a lost controller, which only needs a fresh Start or Enter. No seat claims alter a network identity.

Local diagnostics use virtual controller input and a loopback host. Test with two physical pads and a second LAN machine before relying on wireless recovery or a particular network setup.
