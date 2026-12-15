// TODO: this will become a proper tool later
import { runChallenge } from '/tool/rctf-v2/tests/admin-bot-e2e/tests/helper.ts'

// Without a scorer, only report the length
process.env.SAGEJS_LOCAL ??= '1'

const submittedUrl = process.argv[2];
if (!submittedUrl) {
  throw new Error('Submitted URL is required')
}
const challengeOrigin = new URL(
  process.env.CHALLENGE_ORIGIN ?? 'http://localhost:8000'
)

if (challengeOrigin.protocol !== 'http:' && challengeOrigin.protocol !== 'https:') {
  throw new Error('CHALLENGE_ORIGIN must use HTTP or HTTPS')
}

const originalSource = await Bun.file(
  new URL('./admin-bot.ts', import.meta.url)
).text()
const handlerDeclaration =
  'async handler(ctx: ChallengeContext): Promise<void> {'
const instance = {
  type: challengeOrigin.protocol.slice(0, -1),
  host: challengeOrigin.hostname,
  port: Number(
    challengeOrigin.port || (challengeOrigin.protocol === 'https:' ? 443 : 80)
  ),
}
const source = originalSource.replace(
  handlerDeclaration,
  `${handlerDeclaration}\n    ctx.job.instancerInstances.push(${JSON.stringify(instance)})`
)

if (source === originalSource) {
  throw new Error('Could not inject the local challenge instance')
}

const result = await runChallenge({
  source,
  inputs: { url: submittedUrl },
})

console.log('\nAdmin bot output:')
for (const entry of result.parsed) {
  const extra =
    Object.keys(entry.extra).length > 0 ? ` ${JSON.stringify(entry.extra)}` : ''
  console.log(`[${entry.level}] ${entry.prefix}: ${entry.line}${extra}`)
}

if (!result.success) {
  process.exitCode = 1
}

console.log('\nResult:')
console.log(
  JSON.stringify(
    {
      success: result.success,
      submittedUrl,
      challengeOrigin: challengeOrigin.origin,
    },
    null,
    2
  )
)
