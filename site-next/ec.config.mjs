/** How code looks (Expressive Code). In a file of its own because it holds functions. */

// A terminal session: the prompt and mud's status words in the accent, what is typed in bold. As in
// src/components/Session.astro, which is the landing page's.
const session = {
	name: 'mud',
	scopeName: 'source.mud-session',
	patterns: [
		{ match: '^(\\$) (.*)$', captures: { 1: { name: 'mud.prompt' }, 2: { name: 'mud.command' } } },
		{ match: '^(?=.{12} )( *[A-Z][a-z]+)(?<=^.{12})( .*)$', captures: { 1: { name: 'mud.status' }, 2: { name: 'mud.output' } } },
		{ match: '^.+$', name: 'mud.output' },
	],
	repository: {},
};
const sessionColours = {
	dark: { command: '#f4f6f5', output: '#b4beba', accent: '#7fd1c4' },
	light: { command: '#141917', output: '#4a5551', accent: '#0c5f55' },
};

/** The raised background of site.css, as the colour itself: contrast is worked out from it. */
const raised = ({ theme }) => (theme.type === 'dark' ? '#1c201f' : '#f4f5f5');

// A line that takes the highlighter more than half a second loses its colours, so a busy machine
// would build other pages than an idle one. Here it takes the time it needs.
const patient = {
	name: 'no time limit',
	preprocess: (_, options) => void (options.tokenizeTimeLimit = 0),
};

// What a terminal prints is read to its end, so its lines break. Those of a file do not, nor those
// of the table of `mud status`, whose columns would come apart.
const terminalLines = {
	name: 'terminal lines',
	hooks: {
		preprocessMetadata: ({ codeBlock }) => {
			if (['mud', 'text', 'sh', 'powershell'].includes(codeBlock.language)) codeBlock.props.wrap = !/^Package +From/m.test(codeBlock.code);
		},
	},
};

export default {
	shiki: { langs: [session], transformers: [patient] },
	defaultProps: { frame: 'none' },
	plugins: [terminalLines],
	frames: { showCopyToClipboardButton: true },
	customizeTheme: (theme) => {
		const colours = sessionColours[theme.type];
		theme.settings.push(
			{ scope: 'mud.command', settings: { foreground: colours.command, fontStyle: 'bold' } },
			{ scope: 'mud.output', settings: { foreground: colours.output } },
			{ scope: ['mud.prompt', 'mud.status'], settings: { foreground: colours.accent, fontStyle: 'bold' } }
		);
	},
	styleOverrides: {
		borderRadius: 'var(--radius-l)',
		borderWidth: '0px',
		borderColor: 'transparent',
		codeBackground: raised,
		codeFontSize: '0.8125rem',
		codeLineHeight: '1.6',
		codePaddingInline: '1rem',
		codePaddingBlock: '0.75rem',
		frames: {
			shadowColor: 'transparent',
			editorBackground: raised,
			editorTabBarBackground: raised,
			editorActiveTabBackground: raised,
			editorActiveTabForeground: 'var(--sl-color-gray-2)',
			editorActiveTabBorderColor: 'transparent',
			editorActiveTabIndicatorTopColor: 'transparent',
			editorActiveTabIndicatorBottomColor: 'transparent',
			editorTabBarBorderBottomColor: 'transparent',
			tooltipSuccessBackground: 'var(--sl-color-gray-1)',
			tooltipSuccessForeground: 'var(--sl-color-black)',
		},
	},
};
