import defaultMdxComponents from 'fumadocs-ui/mdx';
import { Tab, Tabs } from 'fumadocs-ui/components/tabs';
import { Step, Steps } from 'fumadocs-ui/components/steps';
import { Accordion, Accordions } from 'fumadocs-ui/components/accordion';
import { File, Files, Folder } from 'fumadocs-ui/components/files';
import { TypeTable } from 'fumadocs-ui/components/type-table';
import type { ComponentProps } from 'react';
import type { MDXComponents } from 'mdx/types';
import { Mermaid } from '@/components/mermaid';
import {
  CompareTable, CpuChart, DriveChart, DriveChecks, KernelTrace, LatencyChart, LifecycleLines, Num, ResultFiles,
  Moments, RunSteps, Scorecard, Stats, Story, StoryPair,
} from '@/components/data';
import { ImageZoom } from 'fumadocs-ui/components/image-zoom';
import { InlineTOC } from 'fumadocs-ui/components/inline-toc';
import { icon } from '@/lib/icons';

import { DemoEmbed } from '@/components/demo-embed';

/** An icon by name, for Cards: <Card icon={<I name="Car" />} ... /> */
const I = ({ name }: { name: string }) => icon(name) ?? null;

export function getMDXComponents(components?: MDXComponents) {
  return {
    ...defaultMdxComponents,
    Tab, Tabs, Step, Steps, Accordion, Accordions, File, Files, Folder, TypeTable, Mermaid,
    Num, Scorecard, LatencyChart, DriveChart, CpuChart, Story, StoryPair, CompareTable, RunSteps, DriveChecks,
    LifecycleLines, ResultFiles, KernelTrace, DemoEmbed, Moments, Stats, I, InlineTOC,
    img: (props) => <ImageZoom {...(props as ComponentProps<typeof ImageZoom>)} />,
    ...components,
  } satisfies MDXComponents;
}

export const useMDXComponents = getMDXComponents;

declare global {
  type MDXProvidedComponents = ReturnType<typeof getMDXComponents>;
}
