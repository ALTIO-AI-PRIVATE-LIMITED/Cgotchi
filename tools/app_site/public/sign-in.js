const message = document.getElementById('loginMsg');
let signingIn = false;

async function finishSignIn({ credential }) {
  if (signingIn) return;
  signingIn = true;
  message.textContent = 'Signing in…';
  try {
    const response = await fetch('/api/auth/google', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ credential }),
    });
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || 'Sign-in failed. Try again.');
    location.replace('/' + location.hash);
  } catch (error) {
    message.textContent = error.message || 'Sign-in failed. Try again.';
    signingIn = false;
  }
}

try {
  const response = await fetch('/api/auth/config');
  const { googleClientId, nonce } = await response.json();
  if (!response.ok || !googleClientId || !nonce) throw new Error('Google sign-in is unavailable. Try again later.');

  await new Promise((resolve, reject) => {
    const script = document.createElement('script');
    script.src = 'https://accounts.google.com/gsi/client';
    script.onload = resolve;
    script.onerror = () => reject(new Error('Google sign-in could not load. Reload the page to try again.'));
    document.head.append(script);
  });
  google.accounts.id.initialize({ client_id: googleClientId, nonce, callback: finishSignIn });
  google.accounts.id.renderButton(document.getElementById('googleBtn'), {
    theme: 'outline', size: 'large', shape: 'pill', text: 'signin_with',
  });
  message.textContent = '';
} catch (error) {
  message.textContent = error.message;
}
