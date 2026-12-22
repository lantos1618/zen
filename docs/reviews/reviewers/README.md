# Zen reviewer prompts

Use these Markdown files to get three independent readings of the same code. The profiles draw on published engineering decisions and project practices. The review criteria and scores are ours. None of the named people took part.

| Profile | Main question | First experiment |
| --- | --- | --- |
| [George Hotz / geohot](geohot.md) | Which work would disappear if an earlier representation changed? | Follow one operation through two outputs and count duplicated decisions. |
| [David Plummer](dave-plummer.md) | What can a user still trust after a failure? | Interrupt a disposable build with invalid input, then retry it. |
| [Tsoding](tsoding.md) | Can a contributor explain a change from a working example? | Predict a tiny program's output, then trace it and its failing neighbour. |

[Compare the first scorecards](../scorecards/README.md)

## Run another review

From the repository root, combine the [shared protocol](protocol.md) with **one** profile. This prints the complete system prompt. Substitute `dave-plummer` or `tsoding` for the other reviews.

```sh
reviewer=geohot
cat docs/reviews/reviewers/protocol.md "docs/reviews/reviewers/$reviewer.md"
```

Use the result as the system prompt in a reviewer that accepts one. In an agent runner with a fixed system role, give the same two files as review instructions. Start a separate context for each profile. Supply the identical worktree, scope, evidence and limits to all reviewers. Hold back previous scores until the reviews are complete.

A suitable task message for the compiler is

```text
Review the current Zen compiler from signature collection to emitted output.
Use the six standard areas. Verify one claim with an isolated local probe.
Identify the revision and any local differences. Return one Markdown scorecard.
Keep source and existing artifacts intact. Do not publish the review.
```

## Compare the results

Keep the six row scores visible. Calculate each mean from the scored rows only. Mark an untested area N/A. A score of 8/10 is a judgment about the evidence in scope. A result of 8/10 probes passed is a measurement.

Check the highest-impact findings against source and rerun small reproductions. Resolve conflicting factual claims before publication. Keep disagreements about priorities visible, especially when removing a layer would also remove a check. Publish a concrete action and a condition for closing it with each review.
