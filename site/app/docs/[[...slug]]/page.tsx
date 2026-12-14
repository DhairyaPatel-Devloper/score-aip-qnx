import { source } from '@/lib/source';
import {
  DocsBody,
  DocsDescription,
  DocsPage,
  DocsTitle,
  MarkdownCopyButton,
  ViewOptionsPopover,
} from 'fumadocs-ui/layouts/docs/page';
import { notFound } from 'next/navigation';
import { getMDXComponents } from '@/components/mdx';
import type { Metadata } from 'next';
import type { ComponentProps } from 'react';
import { createRelativeLink } from 'fumadocs-ui/mdx';
import { getPageImageUrl, gitConfig, repoUrl } from '@/lib/shared';

export default async function Page(props: PageProps<'/docs/[[...slug]]'>) {
  const params = await props.params;
  const page = source.getPage(params.slug);
  if (!page) notFound();
  const RelativeLink = createRelativeLink(source, page);

  const { body: MDX, toc } = await page.data.load();
  const markdownUrl = `/llms.mdx${page.url}.md`;
  // a generated page names the repository file it comes from; a written one is in site/content/docs
  const file = page.data.source ?? `site/content/docs/${page.path}`;

  return (
    <DocsPage
      toc={toc}
      full={page.data.full}
      tableOfContent={{
        style: 'clerk',
        footer: (
          <a href="/demo" className="tl-toc-demo">
            <span>Watch the QNX drive</span>
            <small>42 s, every fault, replayed</small>
          </a>
        ),
      }}
    >
      <DocsTitle>{page.data.title}</DocsTitle>
      <DocsDescription className="mb-0">{page.data.description}</DocsDescription>
      <div className="flex flex-row gap-2 items-center border-b pb-6">
        <MarkdownCopyButton markdownUrl={markdownUrl} />
        <ViewOptionsPopover markdownUrl={markdownUrl} githubUrl={`${repoUrl}/blob/${gitConfig.branch}/${encodeURI(file)}`} />
      </div>
      <DocsBody>
        <MDX
          components={getMDXComponents({
            // relative file paths link to other pages; a link to a picture is a file, not a page, so it gets a
            // plain <a> (Next would otherwise prefetch a page that is not there)
            a: (props: ComponentProps<'a'>) =>
              /\.(png|svg|jpe?g|gif|webp)$/i.test(props.href ?? '')
                ? <a {...props} target="_blank" rel="noreferrer" />
                : <RelativeLink {...(props as ComponentProps<typeof RelativeLink>)} />,
          })}
        />
      </DocsBody>
    </DocsPage>
  );
}

export async function generateStaticParams() {
  return source.generateParams();
}

export async function generateMetadata(props: PageProps<'/docs/[[...slug]]'>): Promise<Metadata> {
  const params = await props.params;
  const page = source.getPage(params.slug);
  if (!page) notFound();

  return {
    title: page.data.title,
    description: page.data.description,
    openGraph: {
      images: getPageImageUrl(page).url,
    },
  };
}
