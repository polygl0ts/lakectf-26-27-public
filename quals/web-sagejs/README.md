# sagejs

> What could possibly go wrong in this official [sagejs](https://github.com/sagemathinc/sagejs) app, they even have their very own HTML sanitizer!

## Deployment notes

This challenge does not have a static flag, it is a **golf** "King of the hill" type challenge where players get more points the shorter their solution payload becomes. The goal is logging the random UUID cookie to the console. The longest payload length during the admin bot execution is automatically measured per submission.

- Points will be awarded based on rank compared to other teams, not length, as described in [Scoring](scorer/README.md#scoring)
- Teams can still see their own best length on the platform and see the length when a submission attempt finishes
- Tied teams receive equal points by sharing the rewards for the positions they occupy
- To avoid timezone start advantage, we will only count points at the _end_ of the CTF, not stacking while the CTF is ongoing
- To disencentivize solution hoarding, we will hide the length of other teams. You only see the placement and points
