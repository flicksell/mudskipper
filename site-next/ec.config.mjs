/** How code looks (Expressive Code). In a file of its own because it holds functions. */

// A terminal session: what is typed stands out from what is printed, by weight and not by colour.
const session = {
	name: 'mud',
	scopeName: 'source.mud-session',
	patterns: [
		{ match: '^(\\$) (.*)$', captures: { 1: { name: 'mud.prompt' }, 2: { name: 'mud.command' } } },
		{ match: '^.+$', name: 'mud.output' },
	],
	repository: {},
};
const sessionColours = {
	dark: { command: '#f4f6f5', output: '#b4beba', prompt: '#96a19d' },
	light: { command: '#141917', output: '#4a5551', prompt: '#56615d' },
};

/** The raised background of site.css, as the colour itself: contrast is worked out from it. */
const raised = ({ theme }) => (theme.type === 'dark' ? '#1c201f' : '#f4f5f5');

export default {
	shiki: { langs: [session] },
	defaultProps: { frame: 'none' },
	frames: { showCopyToClipboardButton: true },
	customizeTheme: (theme) => {
		const colours = sessionColours[theme.type];
		theme.settings.push(
			{ scope: 'mud.command', settings: { foreground: colours.command, fontStyle: 'bold' } },
			{ scope: 'mud.output', settings: { foreground: colours.output } },
			{ scope: 'mud.prompt', settings: { foreground: colours.prompt } }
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
