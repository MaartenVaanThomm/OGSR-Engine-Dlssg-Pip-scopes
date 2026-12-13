# PR builds on Google Drive

*Written by Claude Opus 5.5.*

`.github/workflows/pr-build-drive.yml` uploads the engine archives of every pull request to Google Drive, so testers can download a build without a GitHub account or an expiring Actions artifact.

## What it does

| Event | Action |
|---|---|
| "Main Workflow" finishes successfully for a `pull_request` event | Downloads the run's `OGSR_Engine_SHOC_EDITION_x64_*.7z` artifacts (Release and ReleaseTracyProfiler, ~66 MB each) and syncs them to `OGSR-PR-builds/PR-<n>/` on Drive, replacing the previous build. Adds `BUILD_INFO.txt` (PR, commit, run). Posts or updates one PR comment with an "anyone with the link" folder URL. |
| Pull request closed or merged | Deletes `OGSR-PR-builds/PR-<n>/`. |

- Only pull requests from branches of this repository are uploaded; pull requests from forks are skipped.
- A build whose commit is no longer the PR head (a newer push) is skipped.
- Without the secrets below the workflow does nothing and logs a notice.
- `workflow_run` uses the copy of the workflow on the default branch (`pip-dlssg`), so it starts working only after the workflow is merged there.
- Old archives are deleted without going to the Drive trash, so space frees up at once. Each open PR uses about 135 MB.

## Setup

### 1. Drive owner: create the OAuth client and token

Whoever owns the Drive account does this once. The credentials belong to that Google account.

1. In [Google Cloud console](https://console.cloud.google.com/), create a project (any name).
2. APIs & Services → Library → enable **Google Drive API**.
3. Google Auth Platform (OAuth consent screen): user type **External**, fill in the app name and your email. Publishing requires these on the **Branding** page (leave the logo empty: a logo requires verification):

   | Field | Value |
   |---|---|
   | Application home page | `https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes` |
   | Application privacy policy link | `https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/pip-dlssg/docs/PRIVACY.md` ([PRIVACY.md](PRIVACY.md)) |
   | Authorised domains | `github.com` |

   Then under **Audience**, click **Publish app** to put it in production. In "Testing" mode, refresh tokens expire after 7 days. The `drive.file` scope is non-sensitive, so publishing needs no Google verification.
4. **Clients** → Create client → application type **Desktop app**. Note the client ID and client secret.
5. Install rclone (`winget install Rclone.Rclone`) and run, in a new terminal:

   ```
   rclone config create gdrive drive client_id=<CLIENT_ID> client_secret=<CLIENT_SECRET> scope=drive.file
   ```

   Pass the bare values, without the angle brackets (a client ID looks like `123456-abc.apps.googleusercontent.com`, a secret starts with `GOCSPX-`); a wrong client ID gives `Error 401: invalid_client`. A browser opens; sign in with the Drive account. The "Google hasn't verified this app" warning is expected: Advanced → Go to (app name) → Continue. Then print the token:

   ```
   rclone config show gdrive
   ```

   Copy the whole `token = {...}` JSON value (one line, starting with `{"access_token"`).

`scope=drive.file` limits the token to files and folders it created itself: the token cannot read or delete anything else in the Drive.

### 2. Repository owner: add the secrets

Only a repository admin can add Actions secrets (Settings → Secrets and variables → Actions → New repository secret):

| Secret | Value |
|---|---|
| `GDRIVE_CLIENT_ID` | OAuth client ID from step 1.4 |
| `GDRIVE_CLIENT_SECRET` | OAuth client secret from step 1.4 |
| `GDRIVE_TOKEN` | Token JSON from step 1.5 |

Hand the values over through a private channel, not in an issue, PR or commit. With `gh` the admin can paste them without saving them to disk: `gh secret set GDRIVE_TOKEN -R <owner>/<repo>` (reads from stdin).

Anyone with write access to the repository can read the secrets through a workflow on a branch. The `drive.file` scope keeps that exposure to the PR build folder.

### 3. Merge the workflow into `pip-dlssg`

The next push to an open pull request after that triggers the first upload.

## Troubleshooting

| Symptom | Cause |
|---|---|
| `invalid_grant` / `Token has been expired or revoked` | Consent screen still in Testing (7-day tokens), or the token was revoked. Publish the app, redo step 1.5, update `GDRIVE_TOKEN`. |
| `storageQuotaExceeded` | The Drive is full. Closed PRs are cleaned up automatically; check for leftover `PR-*` folders. |
| Workflow never runs | Not merged into the default branch yet, or "Main Workflow" failed (uploads only follow successful runs). |
| Folder link asks for access | `rclone link` failed to set link sharing; share `OGSR-PR-builds` manually as "Anyone with the link: Viewer". |
