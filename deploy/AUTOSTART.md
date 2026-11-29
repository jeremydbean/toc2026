# Auto-start: starting the server if Oracle stops it

On 2026-11-29 Oracle's system stopped the instance (the end of the free
trial) and the game was down seven hours. `.github/workflows/oci-autostart.yml`
runs `tools/oci_autostart.py` every fifteen minutes:

- **The website answers:** nothing more happens, and Oracle is never asked.
- **The website is silent:** it reads the instance's state from Oracle.
  - **STOPPED:** it starts the instance, and the run is marked failed on
    purpose so GitHub emails you.
  - **Any other state:** it leaves the instance alone.
- **Before the secrets below exist:** it only says it is not set up.

## One-time setup (the owner's: it involves a private key)

1. **A user that can do only this.** In the Oracle console, under
   Identity & Security > Domains > Default domain:
   - create a group `toc-autostart`;
   - create a user `toc-autostart` (no console password; any email you
     own) and add it to the group.

   Then, under Identity & Security > Policies (root compartment), create a
   policy `toc-autostart` with these two statements, putting the
   instance's OCID in place of `<OCID>`:

       Allow group 'Default'/'toc-autostart' to read instances in tenancy where target.instance.id = '<OCID>'
       Allow group 'Default'/'toc-autostart' to use instances in tenancy where all {target.instance.id = '<OCID>', request.permission = 'INSTANCE_POWER_ACTIONS'}

2. **Its API key.** Open the user, go to API keys > Add API key >
   Generate API key pair, download the private key, and click Add. The
   console shows a configuration preview with the user, fingerprint,
   tenancy and region.

3. **The GitHub secrets.** Run these on your Mac (the `gh` CLI, signed
   in). Each command asks you to paste a value, except the key, which is
   read from the file:

       gh secret set OCI_USER        -R jeremydbean/toc2026
       gh secret set OCI_TENANCY     -R jeremydbean/toc2026
       gh secret set OCI_FINGERPRINT -R jeremydbean/toc2026
       gh secret set OCI_REGION      -R jeremydbean/toc2026   # us-ashburn-1
       gh secret set OCI_INSTANCE_ID -R jeremydbean/toc2026
       gh secret set OCI_KEY         -R jeremydbean/toc2026 < ~/Downloads/<the key>.pem

   Then delete the downloaded key file; GitHub holds the only copy it
   needs.

4. **Test it.** In GitHub, go to Actions > OCI auto-start > Run workflow.
   While the site is up, the run should say "the website answers;
   nothing to do".

## Limits

- The user can read the instance and power it on or off, and nothing
  else.
- GitHub may run a scheduled job a few minutes late.
- A host that is running but not answering is left to the game's own
  recovery. Power-cycling it could lose more than it saves.
