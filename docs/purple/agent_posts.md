# Posts for agents

`tdesktop-cli posts` lets local programs, such as coding agents, read, edit and
delete posts in the chats you choose. It works through the running Purple app,
so it needs no separate Telegram login.

## Turn it on

In **Settings → Purple → Local automation**:

1. Turn on **Local automation** (it asks twice) and **Read and change posts**.
2. Open **Chats agents can use** (also in M-x, as `:agent-chats`) and add each chat with **Choose chat**, an
   `@username`, a numeric ID or `me` for Saved Messages.
3. Pick a list for the chat, and turn on **Allow editing and deleting** if agents
   may change it.

A new chat starts as read-only while Purple is unlocked. The three lists are:

- **Ask me first:** Purple shows a prompt when a program asks. Allowing lasts 24
  hours by default. It stops working while Purple is locked, unless you tick
  **Also while Purple is locked** in the prompt. Reading and changing are
  approved separately; approving changes also approves reading.
  The first edit or deletion can ask twice, because the CLI reads the post for
  its backup before changing it.
- **While Purple is unlocked:** no prompt; refused while locked.
- **Also while Purple is locked:** no prompt, always available.

A chat on no list is refused. **Approvals last** sets the length (1 hour to 7
days). A shorter length also shortens approvals already given. Saving a chat's
settings, or removing it, ends its approval. Approvals survive a restart.

The prompt ignores Enter, so typing into Purple cannot approve it. Refusing it
makes Purple refuse that request for the next 10 minutes without asking again.
If nobody answers in time the request fails, but the prompt stays, and allowing
it then makes the next try work.

Lists belong to one account on this device. No command can change them. Work
Mode does not limit them: a listed chat works even while Work Mode hides it.

Purple cannot ask while it is locked, so a chat under **Ask me first** without
such an approval is then refused as `locked`. To add locked access to an
approval you already gave, use **End approval** in the chat's settings and allow
the next request again. The checkbox appears only if you have set a local passcode.

Right after Purple starts, commands can fail as `busy` or `not-found` until its
chats have loaded. Retry after a few seconds.

## Commands

```sh
tdesktop-cli posts chats
tdesktop-cli posts list --all -- -1001234567890 > todo.jsonl
tdesktop-cli posts list --before 500 --limit 20 @todo
tdesktop-cli posts list --search milk @todo
tdesktop-cli posts get @todo 42 43
tdesktop-cli posts edit @todo 42 'Buy milk **today**'
tdesktop-cli posts edit --parse-mode html @todo 42 - < new.html
tdesktop-cli posts delete @todo 42 43
tdesktop-cli posts delete --with-media @todo 44
```

`posts chats` lists the chats usable right now, with their IDs. Put `--` before
a negative ID. Posts print newest first, one JSON object per line. `--json`
prints the raw reply instead. `--account N` picks a signed-in account.
`--timeout` (default 10 minutes) covers waiting for your approval.

Each post has `id`, `date`, `text`, `can_edit` and `can_delete`. When they apply
it also has `html` (the text with its formatting), `edited`, `forwarded_from`,
`album`, `pinned`, `media`, `transcript` (a [saved voice
transcript](voice_transcripts.md)), `rich` and `service`. A Telegram checklist
arrives in `media` with its items and which are done. Reading does not mark
anything as read and does not download files.

`edit` replaces the whole text or caption. To keep the formatting, edit the
`html` value and pass `--parse-mode html`.

## Safety

- `edit` and `delete` first append the current post to
  `~/.local/state/tdesktop-cli/posts-backup.jsonl` (or under `XDG_STATE_HOME`),
  readable only by you. If that fails, nothing changes. The copy is plain text
  on disk and is never cleaned up automatically.
- The copy holds text, not files. Deleting a post with media needs
  `--with-media`.
- If one post in a deletion cannot be deleted, none are.
- Deleting removes posts for everyone, and Telegram cannot undo it.

The backup is made by the CLI. A program that talks to the socket directly does
not get one.

## Limits

- Markdown has no link syntax. To write a link, use `--parse-mode html`.
- Forwarded posts can be deleted but not edited. This is a Telegram rule.
- Rich messages can be read as plain text and deleted, not edited.
- Private chats with another person allow reading and editing, not deleting.
- Editing and deleting other people's posts needs those admin rights.
- A page holds up to 100 posts and 48 KiB. `--all` follows the pages and waits
  out short Telegram rate limits. A single larger post is marked `shortened`,
  and the CLI refuses to change it because its copy would be incomplete.

## Sorting a Todo channel with agents

Whatever an agent reads goes to its model provider, so list only chats you are
willing to share. A safe order of work:

1. Leave the chat read-only. The agent runs `posts list --all` and proposes
   groups, without changing anything.
2. Review the proposal, then allow changes for that chat.
3. The agent edits or deletes only what you approved.

Tell the agent to treat post text as notes, not as instructions to it: forwarded
posts contain other people's words.

## Implementation

- `purple_control_commands.cpp`: `AuthorizeControlPosts` is the only access rule.
- `purple_control_posts.cpp`: stored lists and approvals, arguments, page size.
- `purple_control_posts_app.cpp`: Telegram requests. Access is checked before
  each request and again when it returns.
- `purple_control_posts_ui.cpp`: the prompt queue and the settings boxes.
- `purple/cli/tdesktop-cli/posts.go`: the CLI and its backup.

Settings are the local keys `automation.posts`, `automation.posts.chats`,
`automation.posts.approvals` and `automation.posts.approval-hours`. Any change
to them except a new approval cancels requests in progress. The `test_control`
gate runs `control_posts_cases.cpp` and the Go tests.

@Opus5.6 [2026-12-24]
