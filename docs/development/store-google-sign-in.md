# Google sign-in for the cgotchi App Store

The store requires a Google account. Vercel serves the sign-in page and legal pages publicly. Store pages, catalogs, covers, app bundles, and firmware require a signed session. Reviewer access still uses `ADMIN_EMAILS`.

## Vercel setup

In the `cgotchi-store` project, set these variables for Production. Set them for Preview too if you want to test a branch deployment.

| Variable | Value |
| --- | --- |
| `GOOGLE_CLIENT_ID` | A Google OAuth 2.0 client ID of type **Web application** |
| `SESSION_SECRET` | A random server-only secret of at least 32 characters, for example the output of `openssl rand -hex 32` |

In [Google Auth Platform](https://console.cloud.google.com/auth/clients), add the store's production origin, `https://cgotchi-store-blush.vercel.app`, under the client's **Authorized JavaScript origins**. Add the exact origin of any stable preview or custom domain that will use sign-in. Google Identity Services uses popup mode and sends the credential to the store on the same origin. If the Google OAuth app is in Testing, add the Google accounts that will test sign-in as test users.

Use the [Vercel project settings](https://vercel.com/altio-ai-private-limiteds-projects/cgotchi-store/settings/environment-variables) to store the values. Changing `SESSION_SECRET` invalidates existing store sessions.

## Verify a deployment

The AWS pipeline checks that the staged deployment redirects signed-out visitors, blocks catalog and firmware endpoints, and has sign-in configuration before it promotes the deployment. It runs the same checks on the production alias after promotion.

For a browser check, open the store in a private window. Sign in with Google, verify that the Apps and Firmware tabs load, and sign out. Reload the store and confirm it returns to the sign-in page. The loopback Python preview uses a simulated session. Use Vercel to exercise the Google popup.
