#!/usr/bin/env python3
"""Start the game server's Oracle instance if Oracle has stopped it.

Owner, 2026-11-29: Oracle's system stopped the instance at the end of the
free trial and the game was down seven hours before anyone noticed. Run by
.github/workflows/oci-autostart.yml every fifteen minutes:

  1. If the game's website answers, nothing more: Oracle is never asked.
  2. Otherwise the instance's state is read. STOPPED: it is started, and
     the run exits 1 on purpose, so GitHub emails the owner that it
     happened (a start is worth knowing about: something stopped it).
     STOPPING / STARTING / RUNNING: left alone (a host that is up but not
     answering is the game's own recovery's to fix, not a power cycle's).
  3. Any API error (a 429 included) exits 1; the next run tries again.

Credentials come from the environment, never from the repository:
OCI_USER, OCI_TENANCY, OCI_FINGERPRINT, OCI_REGION, OCI_KEY (the private
key's PEM text) and OCI_INSTANCE_ID -- GitHub secrets of the same names,
for an Oracle user that may only read and power on this one instance
(deploy/AUTOSTART.md). With any of them missing it says so and exits 0:
not set up is not a failure.
"""
from __future__ import annotations

import os
import sys
import urllib.request

NEEDED = ("OCI_USER", "OCI_TENANCY", "OCI_FINGERPRINT", "OCI_REGION", "OCI_KEY",
          "OCI_INSTANCE_ID")
PROBE = os.environ.get("TOC_PROBE_URL", "https://timesofchaos.com/api/ops-summary?only=disk")


def site_answers(url: str = PROBE, timeout: float = 20.0) -> bool:
    """Any HTTP answer counts (a 503 is the site saying it is degraded,
    which is a host that is on). Only no answer at all means down."""
    try:
        with urllib.request.urlopen(url, timeout=timeout):
            return True
    except urllib.error.HTTPError:
        return True
    except Exception:
        return False


def make_client():
    import oci  # imported here, so the tests need no SDK

    config = {
        "user": os.environ["OCI_USER"],
        "tenancy": os.environ["OCI_TENANCY"],
        "fingerprint": os.environ["OCI_FINGERPRINT"],
        "region": os.environ["OCI_REGION"],
        "key_content": os.environ["OCI_KEY"],
    }
    oci.config.validate_config(config)
    return oci.core.ComputeClient(config)


def check(client, instance_id: str, say=print) -> int:
    """The decision, given a client: 0 nothing to do, 1 started (or failed)."""
    try:
        state = client.get_instance(instance_id).data.lifecycle_state
    except Exception as err:  # the SDK's ServiceError, or the network
        say(f"could not read the instance's state: {getattr(err, 'status', '')} "
            f"{getattr(err, 'code', '')} {getattr(err, 'message', err)}".strip())
        return 1
    say(f"the website does not answer; the instance is {state}")
    if state != "STOPPED":
        return 0
    try:
        client.instance_action(instance_id, "START")
    except Exception as err:
        say(f"START was refused: {getattr(err, 'status', '')} {getattr(err, 'code', '')} "
            f"{getattr(err, 'message', err)}".strip() + "; the next run tries again")
        return 1
    say("the instance was STOPPED and has been started. Something stopped it: check the "
        "Oracle console's audit log. This run is marked failed so that GitHub tells you.")
    return 1


def main() -> int:
    missing = [name for name in NEEDED if not os.environ.get(name)]
    if site_answers():
        print("the website answers; nothing to do")
        return 0
    if missing:
        print("the website does not answer, but auto-start is not set up (missing "
              + ", ".join(missing) + "; deploy/AUTOSTART.md)")
        return 0
    return check(make_client(), os.environ["OCI_INSTANCE_ID"])


if __name__ == "__main__":
    sys.exit(main())
