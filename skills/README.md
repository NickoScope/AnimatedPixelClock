# Skills of the panel's agent

A skill is a note the agent reads when a task needs it: `skills/<name>/SKILL.md`, up to 6000 bytes, with a head of
`name` and `description` (the description, up to 220 letters, is what the agent always sees: it has to say when the
skill is needed). They live on the panel's SD card, `/skills/<name>/SKILL.md`, and are added on the portal's page
«Связи агента» under the owner's PIN: no firmware is changed for a skill. The firmware holds only what its code
carries out: the names of the actions and their fields. This folder is their store, as `gallery/` is the screens'.

- `drawing`: what is drawn with the studio (free) and what is written as a program.
- `mechanics`: clocks with hands, gears, little men at work: the rules and the parts as code.
