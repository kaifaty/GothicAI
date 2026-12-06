"""Wait for GitHub's Codex Code Review. Print the checked PR head to stdout."""

import argparse
from datetime import datetime
import json
import re
import subprocess
import sys
import time


SUMMARY = "<!-- codex-pull-request-review-summary -->"
STATE = re.compile(r"^<!-- codex-review-state:v1 (.+?) -->$", re.MULTILINE)
FAILED_AT = re.compile(
    r'^\| [^|]*\*\*Code Review\*\* \| [^|]*\*\*Failed\*\* <relative-time datetime="([^"]+)"',
    re.MULTILINE,
)
QUOTA = "You have reached your Codex usage limits for code reviews."


def review_result(head, comments):
    bot = [c for c in comments if c["user"]["login"] == "chatgpt-codex-connector[bot]"]
    summary = next((c for c in reversed(bot) if c["body"].startswith(SUMMARY)), None)
    if not summary:
        return False, "Waiting for the Codex summary"
    body = summary["body"]
    match = STATE.search(body)
    review = json.loads(match[1]).get("code_review") if match else None
    if not review or review.get("commit_sha") != head:
        return False, "Waiting for Code Review on this commit"
    url = summary["html_url"]
    status = review.get("status")
    if status == "completed":
        findings = review.get("has_any_findings")
        if findings is True:
            return True, f"Code Review completed with findings. Inspect the review threads: {url}"
        if findings is False:
            return True, f"Code Review completed without findings: {url}"
    if status == "failed" and (failed := FAILED_AT.search(body)):
        # The quota notice has no SHA. Use the Code Review row's time, since
        # Security Review can update the same summary independently.
        failed_at = datetime.fromisoformat(failed[1].replace("Z", "+00:00"))
        for comment in reversed(bot):
            if comment["body"].startswith(QUOTA):
                posted = datetime.fromisoformat(comment["created_at"].replace("Z", "+00:00"))
                if 0 <= (posted - failed_at).total_seconds() <= 60:
                    return True, f"Code Review unavailable (quota). Cite {comment['html_url']}"
    return False, f"Code Review status {status!r}; waiting for a verified result: {url}"


def api(endpoint, deadline, *options):
    output = subprocess.check_output(
        ["gh", "api", "repos/{owner}/{repo}/" + endpoint, *options],
        text=True, timeout=max(0, deadline - time.monotonic()),
    )
    return json.loads(output)


def wait(pr):
    deadline = time.monotonic() + 600
    head = None
    while time.monotonic() < deadline:
        try:
            current = api(f"pulls/{pr}", deadline)["head"]["sha"]
            if head is None:
                head = current
            if head != current:
                sys.exit(f"PR head changed from {head} to {current}. Check the new commit.")
            pages = api(f"issues/{pr}/comments?per_page=100", deadline, "--paginate", "--slurp")
            done, message = review_result(head, (c for page in pages for c in page))
            print(message, file=sys.stderr, flush=True)
            if done:
                print(head)
                return
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired, ValueError, KeyError) as exc:
            print(f"Could not verify Code Review: {exc}", file=sys.stderr, flush=True)
        time.sleep(min(60, max(0, deadline - time.monotonic())))
    sys.exit("Code Review was not verified within 10 minutes. Leave the PR open.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pr", type=int, help="pull request number in the current repository")
    wait(parser.parse_args().pr)
