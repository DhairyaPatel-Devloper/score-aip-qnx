import localFont from 'next/font/local';
import type { Metadata, Viewport } from 'next';
import { Provider } from '@/components/provider';
import D from '@/lib/gen/data';
import './global.css';

const barlow = localFont({
  src: [
    { path: './fonts/Barlow-Regular.woff2', weight: '400', style: 'normal' },
    { path: './fonts/Barlow-SemiBold.woff2', weight: '600', style: 'normal' },
  ],
  variable: '--font-barlow',
  display: 'swap',
});
const display = localFont({
  src: [{ path: './fonts/BarlowCondensed-SemiBold.woff2', weight: '600', style: 'normal' }],
  variable: '--font-display',
  display: 'swap',
});
const mono = localFont({
  src: [{ path: './fonts/JetBrainsMono-Regular.woff2', weight: '400', style: 'normal' }],
  variable: '--font-jbm',
  display: 'swap',
});

export const metadata: Metadata = {
  metadataBase: new URL('https://twinlane.dualmindlab.tech'),
  title: { default: 'Twinlane: a safety AI and an LLM co-pilot on one QNX computer', template: '%s | Twinlane' },
  description:
    "Twinlane runs a car's brake-critical AI and its LLM co-pilot on one QNX OS 8.0 computer, each in its own lane: the brake is never late, a crash is back in milliseconds, and only signed models run.",
  icons: { icon: '/favicon.svg' },
  openGraph: {
    title: 'Twinlane: a safety AI and an LLM co-pilot on one QNX computer',
    description: `${D.drive.misses} late brake answers out of ${D.drive.n.toLocaleString('en-US')} on QNX OS 8.0, with the LLM running beside it. Open source.`,
    images: ['/brand/twinlane-card.png'],
  },
  twitter: { card: 'summary_large_image', images: ['/brand/twinlane-card.png'] },
};

export const viewport: Viewport = { themeColor: '#05080b', colorScheme: 'dark' };

export default function Layout({ children }: LayoutProps<'/'>) {
  return (
    <html lang="en" className={`dark ${barlow.variable} ${display.variable} ${mono.variable}`} suppressHydrationWarning>
      <body className="flex flex-col min-h-screen">
        <Provider>{children}</Provider>
      </body>
    </html>
  );
}
