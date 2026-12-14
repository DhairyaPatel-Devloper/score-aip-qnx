import type { BaseLayoutProps } from 'fumadocs-ui/layouts/shared';
import { Mark } from '@/components/mark';
import { appName, repoUrl } from './shared';

export function baseOptions(): BaseLayoutProps {
  return {
    nav: {
      title: (
        <span className="tl-brand">
          <Mark size={22} />
          {appName}
        </span>
      ),
    },
    links: [
      { text: 'Docs', url: '/docs', active: 'nested-url' },
      { text: 'Drive demo', url: '/demo' },
      { text: 'Results', url: '/docs/results', active: 'nested-url' },
      { text: 'Reference', url: '/docs/reference/cli', active: 'nested-url' },
      { text: 'Gallery', url: '/gallery' },
    ],
    githubUrl: repoUrl,
    // one dark theme: Twinlane is a night drive
    themeSwitch: { enabled: false },
  };
}
