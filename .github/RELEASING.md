# Preparing a Windows release

Only the repository owner can run [Prepare Clipfin release](https://github.com/XDeeMaX/Clipfin/actions/workflows/release.yml) successfully. It uses manual dispatch on main. Pushes, tags and schedules do not start builds.

1. Update all four version fields in app.rc and the version in docs/guide.html. Review changes and merge to main. Run the local GPU and overlay checks in the README where appropriate.
2. Choose **Run workflow**, select **main** and enter the new version without a leading v. Leave signing off until SignPath approves the project and setup is complete.
3. The Windows runner builds the console, preview and release programs. It runs the offline game recognition, recorder detection and sound checks without opening capture devices. It verifies executable metadata and packages the executable, portable ZIP, guide, source and checksums.
4. For signing, approve the matching commit in SignPath within 30 minutes. Rejection, timeout or invalid signatures stop the build. There is no automatic unsigned fallback.
5. Review all five assets in the GitHub draft, add release highlights and publish when ready. The draft targets the exact commit used to build it. Resolve any existing draft before retrying the same version.

## One-time signing setup after approval

Enable MFA for GitHub and SignPath. Follow the [GitHub integration guide](https://docs.signpath.io/trusted-build-systems/github) and [Foundation conditions](https://signpath.org/terms). Restrict signing to this repository, main and the reviewed release workflow. Require manual approval. Configure the default artifact as a ZIP containing only Clipfin.exe with product name Clipfin and matching product and file versions.

In GitHub Settings under Secrets and variables → Actions, add the submitter token as the secret SIGNPATH_API_TOKEN. Add SIGNPATH_PROJECT_SLUG, SIGNPATH_POLICY_SLUG and finally SIGNPATH_ORGANIZATION_ID as variables. Once the organization ID is set, the workflow rejects unsigned releases. Never put tokens in source, release inputs or issues.
