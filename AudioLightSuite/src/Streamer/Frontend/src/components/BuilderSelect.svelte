<script lang="ts">
import { ChevronDown } from '@lucide/svelte';
import { Listbox, Popover, useListCollection } from '@skeletonlabs/skeleton-svelte';

// -----------------------------------------------------------------------------

interface BuilderSelectOption {
	value: string;
	label: string;
}

interface BuilderSelectProp {
	label: string;
	value: string;
	options: BuilderSelectOption[];
	onChange: (value: string) => void;
}

// -----------------------------------------------------------------------------

let { label, value, options, onChange }: BuilderSelectProp = $props();
let open = $state(false);
let collection = $derived(useListCollection({ items: options }));
</script>

<Popover {open} onOpenChange={(details) => (open = details.open)} positioning={{ placement: 'bottom-start', sameWidth: true, gutter: 2 }}>
	<Popover.Trigger class="btn preset-tonal-surface builder-select" aria-label={label}>
		<span>{options.find((item) => item.value === value)?.label ?? ''}</span>
		<ChevronDown size={14} />
	</Popover.Trigger>
	<Popover.Positioner class="effect-options-positioner">
		<Popover.Content class="effect-options">
			<Listbox
				{collection}
				value={value ? [value] : []}
				onSelect={(details) => {
					onChange(details.value);
					open = false;
				}}
			>
				<Listbox.Content aria-label={label}>
					{#each options as item (item.value)}
						<Listbox.Item
							{item}
							onclick={() => {
								if (item.value === value) {
									open = false;
								}
							}}
							><Listbox.ItemText>{item.label}</Listbox.ItemText></Listbox.Item
						>
					{/each}
				</Listbox.Content>
			</Listbox>
		</Popover.Content>
	</Popover.Positioner>
</Popover>
