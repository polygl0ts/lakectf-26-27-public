/* PLAYER TLDR:
 * A flag cookie is set on your instance's origin, you should run `console.log(document.cookie)`
 * During your admin bot submission, payload lengths in the hash fragment (decoded) are tracked. Only the longest one counts
 * The shorter your payload, the more points you get based on your rank compared to other teams
 * There's a lot of unimportant code here to properly track all loaded URLs and hopefully avoid 🧀
 */

import { Challenge, type ChallengeContext } from "../types";

type CDPSession = {
  connection():
    | {
        session(id: string): CDPSession | null;
      }
    | undefined;
  detach(): Promise<void>;
  on(event: string, listener: (event: any) => void): void;
  send(method: string, params?: Record<string, unknown>): Promise<any>;
};

type AttachedTarget = {
  sessionId: string;
  targetInfo: { type: string };
  waitingForDebugger: boolean;
};

type ConsoleEvent = {
  type: string;
  args: Array<{ type: string; value?: unknown }>;
};

type ScoreResult = {
  bestScore: number;
  place: number;
  points: number;
  improved: boolean;
};

async function submitScore(
  ctx: ChallengeContext,
  length: number,
): Promise<ScoreResult | null> {
  const scorerUrl = process.env.SAGEJS_SCORER_URL;
  const scorerSecret = process.env.SAGEJS_SCORER_SECRET;
  if (process.env.SAGEJS_LOCAL === "1" && !scorerUrl && !scorerSecret) {
    ctx.output.info("challenge", "Skipping score submission (local)");
    return null;
  }
  if (!scorerUrl || !scorerSecret) {
    throw new Error(
      "SAGEJS_SCORER_URL and SAGEJS_SCORER_SECRET must both be configured",
    );
  }

  const response = await fetch(`${scorerUrl.replace(/\/+$/, "")}/submit`, {
    method: "POST",
    headers: {
      authorization: `Bearer ${scorerSecret}`,
      "content-type": "application/json",
    },
    body: JSON.stringify({ userId: ctx.job.userId, challengeId: "web-sagejs", score: length }),
    // Leave enough room inside the admin bot's overall 25-second timeout.
    signal: AbortSignal.timeout(3_000),
  });
  const body = await response.text();
  if (!response.ok) {
    throw new Error(`scorer rejected result (${response.status}): ${body}`);
  }

  return JSON.parse(body) as ScoreResult;
}

async function observeBrowser(
  ctx: ChallengeContext,
  challengeOrigin: string,
  expectedFlag: string,
) {
  let longestPayloadLength = 0;

  const {
    promise: result,
    resolve: resolveResult,
    reject: rejectResult,
  } = Promise.withResolvers<number | null>();

  function observeUrl(rawUrl: string): void {
    try {
      const url = new URL(rawUrl);
      if (url.origin !== challengeOrigin) {
        return;
      }
      const payload = decodeURIComponent(url.hash.slice(1).split(":~:", 1)[0]);
      longestPayloadLength = Math.max(longestPayloadLength, payload.length);
    } catch {
      // Malformed URLs also fail in the application, don't count them
    }
  }

  function track(pending: Set<Promise<void>>, task: Promise<void>): void {
    pending.add(task);
    void task.finally(() => pending.delete(task)).catch(rejectResult);
  }

  async function awaitPending(pending: Set<Promise<void>>): Promise<void> {
    while (pending.size > 0) {
      await Promise.all(pending);
    }
  }

  const browser = ctx.browserContext.browser();
  const root = (await browser.target().createCDPSession()) as CDPSession;
  const attached = new Set<Promise<void>>();

  async function configure(
    session: CDPSession,
    targetType: string,
    waitingForDebugger: boolean,
  ): Promise<void> {
    const children = new Set<Promise<void>>();

    function attachChild(event: AttachedTarget): void {
      const child = session.connection()?.session(event.sessionId);
      if (!child) {
        rejectResult(
          new Error(`CDP did not create session ${event.sessionId}`),
        );
        return;
      }

      track(
        children,
        configure(child, event.targetInfo.type, event.waitingForDebugger),
      );
    }

    session.on("Target.attachedToTarget", attachChild);

    try {
      if (targetType === "page" || targetType === "iframe") {
        session.on("Page.frameNavigated", (event) => {
          // Page.Frame reports its fragment separately from `url`.
          observeUrl(event.frame.url + (event.frame.urlFragment ?? ""));
        });
        session.on("Page.navigatedWithinDocument", (event) => {
          observeUrl(event.url);
        });
        session.on("Runtime.consoleAPICalled", (event: ConsoleEvent) => {
          // Flag check. Goal: console.log(document.cookie)
          if (
            event.type === "log" &&
            event.args.length === 1 &&
            event.args[0]?.type === "string" &&
            event.args[0].value === expectedFlag
          ) {
            // Successfully observed the flag
            resolveResult(longestPayloadLength);
          }
        });
        await session.send("Page.enable");
        await session.send("Runtime.enable");
      }

      // Attach children and pause to avoid race conditions
      await session.send("Target.setAutoAttach", {
        autoAttach: true,
        waitForDebuggerOnStart: true,
        flatten: true,
        filter: [{ type: "page" }, { type: "iframe" }, { exclude: true }],
      });
      await awaitPending(children);
    } catch (error) {
      rejectResult(error);
    } finally {
      if (waitingForDebugger) {
        await session
          .send("Runtime.runIfWaitingForDebugger")
          .catch(rejectResult);
      }
    }
  }

  root.on("Target.attachedToTarget", (event: AttachedTarget) => {
    const session = root.connection()?.session(event.sessionId);
    if (!session) {
      rejectResult(
        new Error(`CDP did not create root session ${event.sessionId}`),
      );
      return;
    }

    track(
      attached,
      configure(session, event.targetInfo.type, event.waitingForDebugger),
    );
  });

  // Attach tabs and pause to avoid race conditions
  await root.send("Target.setAutoAttach", {
    autoAttach: true,
    waitForDebuggerOnStart: true,
    flatten: true,
    filter: [{ type: "tab" }, { exclude: true }],
  });
  await awaitPending(attached);

  return {
    result,
    root,
    timeout(): void {
      resolveResult(null);
    },
  };
}

export const challenge = new Challenge({
  timeoutMilliseconds: 25_000,
  inputs: {
    url: { pattern: "^https?://.*" },
  },
  browser: "chrome",
  browserArguments: [
    "--no-sandbox",
    "--disable-jit",
    "--disable-wasm",
    "--disable-dev-shm-usage",
    "--disable-features=Prerender2InHeadlessMode",
  ],
  requireInstancerInstancesRunning: true,

  async handler(ctx: ChallengeContext): Promise<void> {
    const { type, host, port } = ctx.job.instancerInstances[0]!;
    const challengeOrigin = new URL(`${type}://${host}:${port}`).origin;
    // Not replayable
    const flag = crypto.randomUUID();
    const expectedFlag = `flag=${flag}`;
    await ctx.browserContext.setCookie({
      name: "flag",
      value: flag,
      url: challengeOrigin,
      path: "/",
      httpOnly: false,
      secure: new URL(challengeOrigin).protocol === "https:",
      sameSite: "Lax",
    });

    const observer = await observeBrowser(ctx, challengeOrigin, expectedFlag);

    try {
      const page = await ctx.browserContext.newPage();

      try {
        await page
          .goto(ctx.input.url!, {
            waitUntil: "domcontentloaded",
            timeout: 10_000,
          })
          .catch(() => {});
        await new Promise((resolve) => setTimeout(resolve, 10_000));
        observer.timeout();

        const longestPayloadLength = await observer.result;
        if (longestPayloadLength === null) {
          ctx.output.info("challenge", "no valid XSS observed");
          return;
        }

        ctx.output.info(
          "challenge",
          `SOLVED! LONGEST PAYLOAD LENGTH: ${longestPayloadLength}`,
        );
        const score = await submitScore(ctx, longestPayloadLength);
        if (score) {
          ctx.output.info(
            "challenge",
            `PERSONAL BEST: ${score.bestScore}; PLACE: ${score.place}; POINTS: ${score.points}; IMPROVED: ${score.improved}`,
          );
        }
      } finally {
        await page.close().catch(() => {});
      }
    } finally {
      observer.timeout();
      await observer.root.detach().catch(() => {});
    }
  },

  hooksConfig: {
    showConsoleLogs: true,
    showBrowserErrors: true,
    showNavigation: true,
    limitTabsNumber: 10,
  },
});
