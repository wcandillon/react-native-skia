import reactNativeWcandillon from 'eslint-config-react-native-wcandillon';

export default [
  ...reactNativeWcandillon,
  {
    ignores: ['node_modules/**', 'out/**', '.next/**', '.source/**', 'next-env.d.ts'],
  },
  {
    files: ['**/*.{ts,tsx,js,jsx}'],
    settings: {
      // The tsconfig.json aliases. collections/* points to .source/, which
      // fumadocs-mdx generates: without this, the import order depends on
      // whether it was generated before the lint.
      'import/internal-regex': '^(@/|collections/)',
    },
    rules: {
      'prefer-destructuring': [
        'error',
        {
          object: true,
          array: false,
        },
      ],
      'no-bitwise': 'off',
      'no-var': 'off',
      '@typescript-eslint/no-var-requires': 'off',
      '@typescript-eslint/no-non-null-assertion': 'off',
      '@typescript-eslint/no-empty-function': 'off',
      // Next.js routes and configs are default exports.
      'import/no-default-export': 'off',
    },
  },
];
