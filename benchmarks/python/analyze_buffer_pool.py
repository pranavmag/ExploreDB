import pandas as pd
import matplotlib.pyplot as plt
from pathlib import Path


RESULT_FILES = {
    "sequential": Path(
        "benchmarks/results/sequential_buffer_pool_results.csv"
    ),
    "hot-cold": Path(
        "benchmarks/results/hot-cold_buffer_pool_results.csv"
    ),
}


def build_summary(df: pd.DataFrame) -> pd.DataFrame:
    return (
        df.groupby([
            "num_pages",
            "buffer_size",
        ])
        .agg(
            hit_rate=("hit_rate", "mean"),
            evictions=("evictions", "mean"),
            median_elapsed_us=("elapsed_us", "median"),
        )
        .reset_index()
    )


def plot_hit_rate_heatmap(
    summary: pd.DataFrame,
    title: str,
) -> None:
    hit_rate_matrix = summary.pivot(
        index="buffer_size",
        columns="num_pages",
        values="hit_rate",
    )

    image = plt.imshow(
        hit_rate_matrix.to_numpy(dtype=float),
        aspect="auto",
        origin="lower",
        vmin=0.0,
        vmax=1.0,
        cmap="viridis",
        interpolation="nearest",
    )

    plt.colorbar(
        image,
        label="Hit Rate",
    )

    plt.xticks(
        range(len(hit_rate_matrix.columns)),
        hit_rate_matrix.columns.tolist(),
    )

    plt.yticks(
        range(len(hit_rate_matrix.index)),
        hit_rate_matrix.index.tolist(),
    )

    plt.gca().set_xticks(
        [
            x - 0.5
            for x in range(
                1,
                len(hit_rate_matrix.columns)
            )
        ],
        minor=True,
    )

    plt.gca().set_yticks(
        [
            y - 0.5
            for y in range(
                1,
                len(hit_rate_matrix.index)
            )
        ],
        minor=True,
    )

    plt.grid(
        which="minor",
        linewidth=1,
    )

    plt.tick_params(
        which="minor",
        bottom=False,
        left=False,
    )

    for row in range(
        len(hit_rate_matrix.index)
    ):
        for col in range(
            len(hit_rate_matrix.columns)
        ):
            value = hit_rate_matrix.iloc[
                row,
                col
            ]

            plt.text(
                col,
                row,
                f"{value:.2f}",
                ha="center",
                va="center",
            )

    plt.xlabel(
        "Working Set Size (pages)"
    )

    plt.ylabel(
        "Buffer Size (frames)"
    )

    plt.title(title)

    plt.show()


def main() -> None:
    for workload, path in RESULT_FILES.items():
        df = pd.read_csv(path)

        summary = build_summary(df)

        print()
        print(f"=== {workload} ===")
        print(summary)

        if workload == "sequential":
            title = (
                "CLOCK — Sequential Workload Hit Rate"
            )

        elif workload == "hot-cold":
            title = (
                "CLOCK — Hot/Cold Workload Hit Rate\n"
                "20% Hot Pages / 80% Hot Access Probability"
            )

        else:
            title = (
                f"CLOCK — {workload} Hit Rate"
            )

        plot_hit_rate_heatmap(
            summary,
            title,
        )


if __name__ == "__main__":
    main()