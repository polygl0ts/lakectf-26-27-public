import { Challenge, type ChallengeContext } from '../src/types'

const getChallengeOrigin = (ctx: ChallengeContext): string => {
  const endpoint = ctx.job.instancerInstances.find(
    instance => instance.type === 'http' || instance.type === 'https'
  )

  if (!endpoint) {
    throw new Error('No HTTP(S) challenge instance endpoint is available')
  }

  return `${endpoint.type}://${endpoint.host}:${endpoint.port}`
}

export const challenge = new Challenge({
  timeoutMilliseconds: 20_000,

  inputs: {
    url: {
      pattern: '^https?://.*',
    },
  },

  handler: async (ctx: ChallengeContext): Promise<void> => {
    const page = await ctx.browserContext.newPage()
    const flag = ctx.job.flags[0]?.flag ?? ctx.job.flag
    const challengeOrigin = getChallengeOrigin(ctx)

    await ctx.browserContext.setCookie({
      name: 'flag',
      value: flag,
      url: challengeOrigin,
      path: '/',
      httpOnly: false,
      secure: new URL(challengeOrigin).protocol === 'https:',
      sameSite: 'Lax',
    })

    await page.goto(ctx.input.url!, {
      waitUntil: 'domcontentloaded',
      timeout: 10_000,
    })
    await new Promise(resolve => setTimeout(resolve, 10_000))
  },

  hooksConfig: {
    showConsoleLogs: true,
    showBrowserErrors: true,
    showNavigation: true,
    limitTabsNumber: -1,
  },

  requireInstancerInstancesRunning: true,
})
